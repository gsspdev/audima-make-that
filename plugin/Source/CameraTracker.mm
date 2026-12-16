#import <AVFoundation/AVFoundation.h>
#import <Vision/Vision.h>

#include "CameraTracker.h"

#include <mach/mach_time.h>

namespace drift
{
static double nowMs()
{
    static mach_timebase_info_data_t tb;
    if (tb.denom == 0)
        mach_timebase_info (&tb);
    return (double) mach_absolute_time() * (double) tb.numer / (double) tb.denom / 1.0e6;
}
} // namespace drift

@interface DriftCameraDelegate : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
@property (nonatomic, assign) drift::HandHub* hub;
@property (nonatomic, assign) drift::CameraPreview* preview;
@property (nonatomic, strong) VNDetectHumanHandPoseRequest* request;
@property (atomic, assign) BOOL active;
@end

@implementation DriftCameraDelegate

- (void)captureOutput:(AVCaptureOutput*)output didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer fromConnection:(AVCaptureConnection*)connection
{
    if (! self.active)
        return;
    CVPixelBufferRef pixels = CMSampleBufferGetImageBuffer (sampleBuffer);
    if (pixels == nullptr)
        return;

    drift::Point points[2];
    int count = 0;
    VNImageRequestHandler* handler = [[VNImageRequestHandler alloc] initWithCVPixelBuffer:pixels options:@{}];
    NSError* error = nil;
    if ([handler performRequests:@[ self.request ] error:&error])
    {
        NSArray<VNHumanHandPoseObservationJointName>* palm = @[
            VNHumanHandPoseObservationJointNameWrist, VNHumanHandPoseObservationJointNameIndexMCP,
            VNHumanHandPoseObservationJointNameMiddleMCP, VNHumanHandPoseObservationJointNameRingMCP,
            VNHumanHandPoseObservationJointNameLittleMCP
        ];
        for (VNHumanHandPoseObservation* hand in self.request.results)
        {
            NSDictionary<VNHumanHandPoseObservationJointName, VNRecognizedPoint*>* joints =
                [hand recognizedPointsForJointsGroupName:VNHumanHandPoseObservationJointsGroupNameAll error:nil];
            double x = 0, y = 0;
            int used = 0;
            for (VNHumanHandPoseObservationJointName name in palm)
            {
                VNRecognizedPoint* p = joints[name];
                if (p != nil && p.confidence > 0.3f)
                {
                    x += p.location.x;
                    y += p.location.y;
                    ++used;
                }
            }
            if (used >= 3 && count < 2)
            {
                // Vision: origin bottom-left, so y is already "height". Mirror x for the player.
                points[count].x = drift::clampf ((float) (1.0 - x / used), 0.0f, 1.0f);
                points[count].h = drift::clampf ((float) (y / used), 0.0f, 1.0f);
                ++count;
            }
        }
    }
    if (self.hub != nullptr)
        self.hub->push (drift::HandHub::camera, points, count, drift::nowMs());
    [self writePreview:pixels];
}

- (void)writePreview:(CVPixelBufferRef)pixels
{
    drift::CameraPreview* pv = self.preview;
    if (pv == nullptr || CVPixelBufferGetPixelFormatType (pixels) != kCVPixelFormatType_32BGRA)
        return;
    CVPixelBufferLockBaseAddress (pixels, kCVPixelBufferLock_ReadOnly);
    const int srcW = (int) CVPixelBufferGetWidth (pixels), srcH = (int) CVPixelBufferGetHeight (pixels);
    const size_t stride = CVPixelBufferGetBytesPerRow (pixels);
    const uint8_t* base = (const uint8_t*) CVPixelBufferGetBaseAddress (pixels);
    const int w = 240, h = srcW > 0 ? std::max (1, srcH * w / srcW) : 1;
    if (base != nullptr && srcW > 0 && srcH > 0)
    {
        pv->lock.lock();
        pv->argb.resize ((size_t) (w * h));
        for (int y = 0; y < h; ++y)
        {
            const uint8_t* row = base + (size_t) (y * srcH / h) * stride;
            for (int x = 0; x < w; ++x)
            {
                const uint8_t* px = row + (size_t) (x * srcW / w) * 4;
                pv->argb[(size_t) (y * w + x)] = 0xff000000u | ((uint32_t) px[2] << 16) | ((uint32_t) px[1] << 8) | px[0];
            }
        }
        pv->width = w;
        pv->height = h;
        pv->frame++;
        pv->lock.unlock();
    }
    CVPixelBufferUnlockBaseAddress (pixels, kCVPixelBufferLock_ReadOnly);
}

@end

namespace drift
{
struct CameraTracker::Impl
{
    HandHub& hub;
    CameraPreview previewData;
    std::atomic<State> state { State::off };
    std::atomic<bool> wanted { false };
    AVCaptureSession* session = nil;
    DriftCameraDelegate* delegate = nil;
    // Session start/stop and frame delivery use separate queues so stopping never waits on a frame.
    dispatch_queue_t queue = dispatch_queue_create ("drift.camera.session", DISPATCH_QUEUE_SERIAL);
    dispatch_queue_t videoQueue = dispatch_queue_create ("drift.camera.frames", DISPATCH_QUEUE_SERIAL);

    explicit Impl (HandHub& h) : hub (h) {}

    void begin() // on the session queue
    {
        if (! wanted.load() || session != nil)
            return;
        AVCaptureDevice* device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
        NSError* error = nil;
        AVCaptureDeviceInput* input = device != nil ? [AVCaptureDeviceInput deviceInputWithDevice:device error:&error] : nil;
        if (input == nil)
        {
            state = device == nil ? State::noCamera : State::failed;
            return;
        }
        AVCaptureSession* s = [[AVCaptureSession alloc] init];
        if ([s canSetSessionPreset:AVCaptureSessionPreset640x480])
            s.sessionPreset = AVCaptureSessionPreset640x480;
        AVCaptureVideoDataOutput* output = [[AVCaptureVideoDataOutput alloc] init];
        output.videoSettings = @{ (NSString*) kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA) };
        output.alwaysDiscardsLateVideoFrames = YES;

        delegate = [[DriftCameraDelegate alloc] init];
        delegate.hub = &hub;
        delegate.preview = &previewData;
        delegate.request = [[VNDetectHumanHandPoseRequest alloc] init];
        delegate.request.maximumHandCount = 2;
        delegate.active = YES;
        [output setSampleBufferDelegate:delegate queue:videoQueue];

        if (! [s canAddInput:input] || ! [s canAddOutput:output])
        {
            state = State::failed;
            delegate = nil;
            return;
        }
        [s addInput:input];
        [s addOutput:output];
        session = s;
        [s startRunning];
        state = s.isRunning ? State::running : State::failed;
    }

    void end() // on the session queue
    {
        if (delegate != nil)
            delegate.active = NO;
        if (session != nil)
            [session stopRunning];
        session = nil;
        delegate = nil;
        previewData.lock.lock();
        previewData.width = previewData.height = 0;
        previewData.frame++;
        previewData.lock.unlock();
        state = State::off;
    }
};

CameraTracker::CameraTracker (HandHub& hub) : impl (std::make_shared<Impl> (hub)) {}

CameraTracker::~CameraTracker()
{
    impl->wanted = false;
    auto keep = impl;
    dispatch_sync (impl->queue, ^{ keep->end(); });
    dispatch_sync (impl->videoQueue, ^{}); // let a frame that is mid-flight finish before the hub goes away
}

void CameraTracker::start()
{
    if (impl->wanted.exchange (true))
        return;
    auto keep = impl; // keeps the session state alive if the plug-in is deleted while macOS is asking
    const AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (status == AVAuthorizationStatusDenied || status == AVAuthorizationStatusRestricted)
    {
        impl->state = State::denied;
        return;
    }
    impl->state = State::starting;
    if (status == AVAuthorizationStatusAuthorized)
    {
        dispatch_async (impl->queue, ^{ keep->begin(); });
        return;
    }
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                             completionHandler:^(BOOL granted) {
                                 if (granted)
                                     dispatch_async (keep->queue, ^{ keep->begin(); });
                                 else
                                     keep->state = State::denied;
                             }];
}

void CameraTracker::stop()
{
    if (! impl->wanted.exchange (false))
        return;
    auto keep = impl;
    dispatch_async (impl->queue, ^{ keep->end(); });
}

CameraTracker::State CameraTracker::getState() const { return impl->state.load(); }

std::string CameraTracker::getStatusText() const
{
    switch (getState())
    {
        case State::off: return "camera off";
        case State::starting: return "camera starting\xe2\x80\xa6";
        case State::running: return "camera on";
        case State::denied: return "camera blocked \xe2\x80\x94 allow the host app under System Settings > Privacy & Security > Camera";
        case State::noCamera: return "no camera found";
        case State::failed: return "camera could not start";
    }
    return {};
}

CameraPreview& CameraTracker::preview() { return impl->previewData; }
} // namespace drift
