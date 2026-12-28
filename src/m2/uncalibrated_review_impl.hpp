// The still review writer, included by still_review.cpp inside a0::m2 after the shared tools of review_io.hpp. It writes files
// through those tools only, and hashes with ReviewSha256 (still_review.cpp).
namespace experimental {
namespace {
EncodedJpegIdentity EncodeReview(IWICImagingFactory* factory,Image& image,const std::filesystem::path& path){
    ComPtr<NewJpegStream> stream(new NewJpegStream(path));
    IWICBitmapEncoder* raw{};CheckHresult(factory->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&raw),"review encoder");ComPtr<IWICBitmapEncoder> encoder(raw);
    CheckHresult(encoder->Initialize(stream.get(),WICBitmapEncoderNoCache),"review encoder init");
    IWICBitmapFrameEncode* frame_raw{};IPropertyBag2* properties_raw{};
    CheckHresult(encoder->CreateNewFrame(&frame_raw,&properties_raw),"review frame");
    ComPtr<IWICBitmapFrameEncode> frame(frame_raw);ComPtr<IPropertyBag2> properties(properties_raw);
    CheckHresult(frame->Initialize(properties.get()),"review frame init");CheckHresult(frame->SetSize(image.width,image.height),"review dimensions");
    WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;CheckHresult(frame->SetPixelFormat(&format),"review BGR");
    if(format!=GUID_WICPixelFormat24bppBGR)throw std::runtime_error("review encoder rejected BGR");
    CheckHresult(frame->WritePixels(image.height,image.width*3,static_cast<UINT>(image.bgr.size()),image.bgr.data()),"review pixels");
    CheckHresult(frame->Commit(),"review frame commit");CheckHresult(encoder->Commit(),"review commit");
    frame.reset();properties.reset();encoder.reset();const auto bytes=stream->Snapshot();return stream->Identity(bytes,ReviewSha256);
}
std::string ReviewPathJson(const std::filesystem::path& path){
    const auto u8=path.generic_u8string();return a0::common::protocol_json::JsonEscape(std::string(reinterpret_cast<const char*>(u8.data()),u8.size()));
}
// #405 W4. The expected B-to-A translation of the profile's fixed mapping, in the pixels of the
// oriented frames the tile estimator works in (A left, B right): B's grid centre goes to the document
// by B's fixed mapping (the centre of the scale correction) and from there to A's raw pixel. A shift is
// the same in both pixel conventions; the frames' turn turns it with them (TurnVector, for a half turn
// only its sign). `width` and `height` are the stored size; the bounds are the turned frames'. Both
// frames must be turned alike: with two counts there is no one start, and the answer is false (the
// estimate is then undetermined and the composite keeps the condition's mapping). False also where
// either mapping has no point or the position is not one the estimator accepts as a start.
bool LensEstimatorPrior(const FixedCompositeProfileBinding& profile,SideTurns turns,unsigned width,unsigned height,int& x,int& y){
    try{
        if(turns.left!=turns.right)return false;
        const auto& p=profile.parameters;
        const auto document=FixedCompositeScaleCenterMm(p.camera_b);
        render::Point on_a{};
        if(!render::TryProjectDocument(p.camera_a,document,on_a))return false;
        const render::Point d=TurnVector(render::Point{on_a.x-(static_cast<double>(width)-1)/2,on_a.y-(static_cast<double>(height)-1)/2},turns.left);
        const double dx=d.x,dy=d.y;
        const auto turned=TurnedSize(width,height,turns.left);
        if(!std::isfinite(dx) || !std::isfinite(dy) || std::abs(dx)>=turned.width || std::abs(dy)>=turned.height)return false;
        x=static_cast<int>(std::llround(dx));y=static_cast<int>(std::llround(dy));
        return x>0 && x<static_cast<int>(turned.width) && std::abs(y)<static_cast<int>(turned.height);
    }catch(const std::invalid_argument&){return false;}
}
// The counts the capture's pictures were stored with, by side: its placement's when the request says one, otherwise its orientation for
// both (the older captures and the development paths, all with A on the left).
SideTurns CaptureSideTurns(const StillReviewRequest& r){
    return r.placement?SideTurnsOf(r.placement->placement):SideTurnsOfMount(r.geometry.orientation);
}
std::string SideTurnsText(const SideTurns& turns){
    return "left "+std::to_string(turns.left.Count())+" right "+std::to_string(turns.right.Count());
}
// #417, #437: the cheap check of a capture's candidate mapping is CheckRegisteredMappingCover (fixed_composite_creation_v3.cpp) itself, on
// the review's threads: the one check that a hand step and an estimate of the live view are given too, so a position that passed it there
// passes it here. It reads the D810 frame's size only, never the captured frames.
MappingCoverCheck RegisteredMappingCoverOnThreads(const render::DocumentRenderParameters& parameters,const RegisteredMapping& mapping,
    std::uint32_t seam_column,const SeamBlendSettings& blend,unsigned threads){
    const auto cover=CheckRegisteredMappingCover(parameters,mapping,seam_column,blend,threads);
    return {cover.seam_covered,cover.output_covered};
}
bool SameLensRaster(const render::OutputRaster& a,const render::OutputRaster& b){
    return a.region_um.left==b.region_um.left && a.region_um.top==b.region_um.top && a.region_um.right==b.region_um.right && a.region_um.bottom==b.region_um.bottom &&
        a.dpi==b.dpi && a.width_pixels==b.width_pixels && a.height_pixels==b.height_pixels;
}
}
// RegisteredMappingCoverOnThreads, exported (declared in still_review.hpp) so that a test can hold the capture's check against the others: a hand
// step of the confirmed position is checked before the capture makes this one, so the two have to answer alike (#437). The frames are not read.
MappingCoverCheck RegisteredMappingCoverOfCapturedFrames(const render::DocumentRenderParameters& parameters,const RegisteredMapping& mapping,
    std::uint32_t seam_column,const SeamBlendSettings& blend,const render::BgrImage&,const render::BgrImage&,unsigned threads){
    return RegisteredMappingCoverOnThreads(parameters,mapping,seam_column,blend,threads);
}
#include "still_review_report_impl.hpp"
namespace {
// The pieces of the writer that the result screen's preview of a remake shares with it (LoadRemakePreviewSource, DrawRemakePreview), so
// that both check, decode and ask the capture the same way.
bool ReviewHashValid(const std::string& hash){return hash.size()==64 && hash.find_first_not_of("0123456789abcdef")==std::string::npos;}
// The source hashes and the pair identity of every review.
void CheckReviewIdentity(const StillReviewRequest& r){
    if(!ReviewHashValid(r.camera_a_sha256) || !ReviewHashValid(r.camera_b_sha256) || r.pair_id.empty() || r.pair_id.size()>80 ||
        r.pair_id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")!=std::string::npos)
        throw std::invalid_argument("review needs exact source hashes and pair identity");
}
// #445: a remake from the saved photos copies the estimate of the pair's first composite and draws with a position of this condition.
void CheckRemakeFromSavedPhotos(const StillReviewRequest& r){
    if(r.prior_stages && (!r.fixed_composite_registration || !r.fixed_composite_registration->confirmed_position || r.manual_revision ||
        r.fixed_composite_registration->confirmed_position->condition_sha256!=r.fixed_composite_registration->condition_sha256 || !ReviewHashValid(r.prior_stages->report_sha256)))
        throw std::invalid_argument("a remake from the saved photos needs the registered fixed composite, a confirmed position of its condition and the first composite's report hash");
}
// #417: the registered fixed composite (condition v3) owns geometry and seam too. Its profile is the calibration; the capture
// adds B's pose, the paper surface and layer 2 (capture_registration.hpp). Called only with r.fixed_composite_registration set.
struct RegisteredComposite {const FixedCompositeConditionV3* condition{};const FixedCompositeProfileBinding* profile{};};
RegisteredComposite CheckRegisteredComposite(const StillReviewRequest& r){
    const auto& g=*r.fixed_composite_registration;
    if(r.fixed_composite || r.fixed_composite_lens || r.manual_revision || r.automatic_alignment || r.blend!=BlendMethod::linear_feather || !g.condition || !g.profile ||
        !ReviewHashValid(g.condition_sha256))
        throw std::invalid_argument("registered fixed composite review is exclusive and needs the condition, its profile and the condition hash");
    if(g.thread_count>kSeamBlendMaxThreads)throw std::invalid_argument("registered fixed composite review: thread count must be 0 (one per hardware thread) or 1..256");
    const RegisteredComposite out{g.condition,g.profile};
    // A position the report cannot carry is refused before anything is created.
    if(g.confirmed_position)ValidateConfirmedPosition(*g.confirmed_position);
    // The report is v13, which carries no position with a slope across the width (as v10).
    if(g.confirmed_position){if(const char* fault=ConfirmedPositionV10Fault(*g.confirmed_position);*fault)throw std::invalid_argument(std::string("confirmed position: ")+fault);}
    // A capture draws with the condition, so a base pose outside the envelope is refused here whatever the revision's kind.
    try{ValidateFixedCompositeConditionV3(*out.condition);RequireFixedCompositeBasePoseInEnvelopeV3(*out.condition);}
    catch(const FixedCompositePoseOutsideEnvelope& error){throw FixedCompositeUnavailable(FixedCompositeSkip::pose_outside_envelope,error.what());}
    catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::condition_invalid,error.what());}
    if(out.profile->profile_file_sha256!=out.condition->source.profile_file_sha256 || out.profile->profile_fingerprint_sha256!=out.condition->source.profile_fingerprint_sha256 ||
        !SameLensRaster(out.profile->parameters.raster,out.condition->raster))
        throw FixedCompositeUnavailable(FixedCompositeSkip::profile_differs,"the profile binding is not the one the condition names");
    return out;
}
// #417: the registered composite decodes A and B at the same time, B on its own apartment and factory.
void DecodeOriginalsTogether(IWICImagingFactory* factory,const LockedReadFile& a_file,const LockedReadFile& b_file,JpegSnapshot& a,JpegSnapshot& b){
    std::exception_ptr b_error;
    std::thread decode_b([&]{try{ComApartment b_apartment;auto b_factory=CreateFactory();b=ReadJpegSnapshot(b_factory.get(),b_file,"review CAM-B",true,ReviewSha256);}
        catch(...){b_error=std::current_exception();}});
    try{a=ReadJpegSnapshot(factory,a_file,"review CAM-A",true,ReviewSha256);}catch(...){decode_b.join();throw;}
    decode_b.join();
    if(b_error)std::rethrow_exception(b_error);
}
// The registered composite's frames: the condition's orientation, and the profile's frame size (its mapping is defined on it).
void CheckRegisteredFrames(const FixedCompositeConditionV3& c,const StillReviewRequest& r,std::uint32_t width,std::uint32_t height){
    if(c.orientation!=r.geometry.orientation)
        throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,std::string("condition ")+std::string(MountOrientationName(c.orientation))+", capture "+std::string(MountOrientationName(r.geometry.orientation)));
    // #463: a capture that says how its bodies were placed was turned as the condition was, side by side (SideTurnsOfCondition; a v4
    // condition's orientation is normal for counts it cannot say), and says the condition's placement (the provisional condition has the
    // placement it was made for). A capture that says no placement is taken with the condition's.
    if(r.placement && SideTurnsOf(r.placement->placement)!=SideTurnsOfCondition(c))
        throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,"condition quarter turns "+SideTurnsText(SideTurnsOfCondition(c))+", capture "+SideTurnsText(SideTurnsOf(r.placement->placement)));
    if(r.placement && r.placement->placement!=PlacementOfCondition(c))
        throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,"condition placement "+RigPlacementJson(PlacementOfCondition(c))+", capture "+RigPlacementJson(r.placement->placement));
    if(width!=kD810SensorWidthPixels || height!=kD810SensorHeightPixels)
        throw FixedCompositeUnavailable(FixedCompositeSkip::size_differs,"profile frame "+std::to_string(kD810SensorWidthPixels)+"x"+std::to_string(kD810SensorHeightPixels)+", capture "+std::to_string(width)+"x"+std::to_string(height));
}
// #463: the placement a registered composite's report carries for request `r` with condition `c`: the request's placement, or, when the
// request says none, the condition's own when one MountOrientation cannot say it (not provisional, the layout record read); then only in
// the form a report carries it (NeedsPlacementInReport), nothing otherwise. The one rule of the writer's report and of the check of a remake.
std::optional<CompositePlacement> PlacementInReportOf(const StillReviewRequest& r,const FixedCompositeConditionV3& c){
    std::optional<CompositePlacement> composite=r.placement;
    if(!composite && !IsMountOrientationPlacement(PlacementOfCondition(c))){CompositePlacement p;p.placement=PlacementOfCondition(c);composite=p;}
    return NeedsPlacementInReport(composite)?composite:std::nullopt;
}
// #445: the pair's first composite, whose estimate a remake from the saved photos copies (stages 1 to 3 are not run again). It must
// be a report v11 to v14 of this pair, these originals and this geometry, made with this condition, profile, seam, raster and layout;
// anything else is refused before anything is created. Its report stays locked (parent_file) through the new report's persistence, as a
// restitch parent's does.
// #463: the remake's report must carry the placement the first one carries (the placement, the provisional mark, the parent condition and
// the unreadable record alike), so a remake keeps the placement it was made with and never makes a composite of a provisional condition a
// calibrated one, whoever asks for it (design M8; the camera agent's RemakeBasisOf checks the same before it offers a remake).
CaptureRegistration LoadPriorRegistration(const StillReviewRequest& r,const FixedCompositeConditionV3& c,const FixedCompositeProfileBinding& profile,
    const std::filesystem::path& a_path,const std::filesystem::path& b_path,V2PathPins& pins,std::unique_ptr<LockedReadFile>& parent_file){
    const auto& prior=*r.prior_stages;
    const auto parent=LoadSavedStillReview(prior.report);
    if(parent.report_sha256!=prior.report_sha256 || parent.pair_id!=r.pair_id ||
        parent.camera_a_original!=a_path || parent.camera_b_original!=b_path ||
        parent.camera_a_sha256!=r.camera_a_sha256 || parent.camera_b_sha256!=r.camera_b_sha256 ||
        !SameReviewGeometry(parent.geometry,r.geometry) || parent.placement!=PlacementInReportOf(r,c))
        throw std::invalid_argument("first composite differs from original pair");
    const auto& f=parent.fixed_composite_registration;
    // The v8 to v10 records carry no photo correction and no warning tolerance; a v11 record always carries both.
    if(!f || !f->registration.photo_correction || !f->registration.warning_tolerance)throw std::invalid_argument("first composite is not a registered composite of report v11");
    const content_registration::RegistrationGeometry layout{c.seam.column,kSeamBlendDesign.width_pixels,c.registration.geometry.omega_margin_px,c.registration.geometry.guard_px,c.registration.geometry.band_half_width_px};
    if(f->condition_sha256!=r.fixed_composite_registration->condition_sha256 || f->profile_file_sha256!=profile.profile_file_sha256 ||
        f->profile_fingerprint_sha256!=profile.profile_fingerprint_sha256 || f->seam_column!=c.seam.column ||
        !SameLensRaster(f->raster,profile.parameters.raster) || f->layout.seam_column!=layout.seam_column ||
        f->layout.mixing_width_px!=layout.mixing_width_px || f->layout.omega_margin_px!=layout.omega_margin_px ||
        f->layout.guard_px!=layout.guard_px || f->layout.band_half_width_px!=layout.band_half_width_px)
        throw std::invalid_argument("first composite was made with another condition, profile, seam, raster or layout");
    pins.Pin(parent.report);parent_file=std::make_unique<LockedReadFile>(parent.report,false,true);
    if(ToLowerHex(ReviewSha256(parent_file->ReadAll(256*1024)))!=prior.report_sha256)
        throw std::invalid_argument("first composite changed before lock");
    return f->registration;
}
// The capture's request of the registered composite: the condition, the profile, the frames, the threads and the time left. The one place
// that builds it, for the writer and for the preview.
CaptureRegistrationRequest RegisteredCaptureRequestOf(const StillReviewRequest& r,const FixedCompositeConditionV3& c,const FixedCompositeProfileBinding& profile,
    const Image& camera_a,const Image& camera_b,unsigned review_threads,std::function<double()> remaining_ms){
    CaptureRegistrationRequest q;
    q.camera_a=&camera_a;q.camera_b=&camera_b;q.parameters=&profile.parameters;
    q.estimator.geometry={c.seam.column,kSeamBlendDesign.width_pixels,c.registration.geometry.omega_margin_px,c.registration.geometry.guard_px,c.registration.geometry.band_half_width_px};
    q.estimator.envelope=c.registration.envelope;q.estimator.limits=c.registration.limits;q.estimator.design=content_registration::kRegistrationDesignDraft;
    q.base_pose=c.base_pose;
    q.lines.envelope=c.registration.envelope;q.lines.surface_envelope=c.registration.surface_envelope;q.lines.apply_beyond_envelope=c.registration.apply_beyond_envelope;
    q.lines.surface_scale_warn_percent=c.registration.surface_scale_warn_percent;
    if(c.registration.parallax)q.lines.max_lift_mm=c.registration.parallax->max_lift_mm;
    q.lines.seam_limit_px=c.seam_gate.limit_px;q.lines.seam_guard_band_px=c.seam_gate.guard_band_px;
    q.blend=kSeamBlendDesign;q.design=CaptureRegistrationDesignDraft();
    // The cheap check of each candidate (addendum 11.23.4) from the condition library: the seam with half the blend inside
    // both covers on every row and the output's outer edge covered, from the mapping and the D810 frame's size alone (no
    // pixel is read; the composite takes its band once, inside RenderMappedFixedSeam). It is CheckRegisteredMappingCover on
    // the review's threads, the check a hand step and an estimate of the live view are given (RegisteredMappingCoverOnThreads).
    const auto* profile_parameters=&profile.parameters;const auto seam=c.seam.column;
    q.cover_check=[profile_parameters,seam,review_threads](const RegisteredMapping& m){
        return RegisteredMappingCoverOnThreads(*profile_parameters,m,seam,kSeamBlendDesign,review_threads);
    };
    // The writer's time left; empty for the preview (no deadline: every stage runs, and none of stage 4 depends on it).
    q.remaining_ms=std::move(remaining_ms);
    q.thread_count=review_threads;
    // #437: the window's confirmed position and the condition it is compared with. The estimate does not see them (p_b stays its start).
    q.confirmed_position=r.fixed_composite_registration->confirmed_position;q.condition_sha256=r.fixed_composite_registration->condition_sha256;
    // The photo correction's lower limit, when the condition carries it (no value in code: without it the position is never corrected).
    if(c.registration.photo_correction)q.photo_correction_minimum_difference_px=c.registration.photo_correction->minimum_seam_difference_px;
    q.live_takes_photo_correction=r.fixed_composite_registration->live_takes_photo_correction;
    // #471: the revision in force keeps a position that a person set (kind manual-adjustment), and the capture is made with that condition
    // itself (a condition made in memory for another placement is not the one a person kept).
    q.condition_position_kept_by_hand=c.revision.change.kind==FixedCompositeRevisionKind::manual_adjustment && !(r.placement && r.placement->provisional);
    return q;
}
}
StillReviewResult WriteUncalibratedStillReview(const StillReviewRequest& r){
    // The registered fixed composite (condition v3) of a pair capture runs after both originals are saved, and a window that closes
    // meanwhile does not take the composite away (#437): from the first check that finds the deadline passed it drops every stage it
    // still can (the remaining time it gives the stages is 0; the photo correction's remake is one of them), draws with the position it
    // was given or else the condition's own, and writes its JPEG and its report. `deadline_passed` is set and stays set. Every other
    // review keeps the rule it had (a calibration's sample included: its request does not set survives_deadline): a check that finds
    // the deadline passed stops the writer with an exception while the JPEG is not yet saved.
    // Tests can make the n-th check (and every later one) find the deadline passed (SetReviewDeadlineExpiresAtCheckTestHook).
    bool deadline_passed=false;
    unsigned deadline_checks=0;
    const bool survives_deadline=r.fixed_composite_registration && r.fixed_composite_registration->survives_deadline;
    const auto active=[&]{
        const auto forced=review_deadline_expires_at_check.load(std::memory_order_acquire);
        ++deadline_checks;
        if(std::chrono::steady_clock::now()>=r.deadline || (forced && deadline_checks>=forced)){
            if(!survives_deadline)throw std::runtime_error("review transaction deadline; files retained");
            deadline_passed=true;
        }
    };
    const auto note_deadline=[&]{if(std::chrono::steady_clock::now()>=r.deadline)deadline_passed=true;};
    active();
    const auto hash_valid=&ReviewHashValid;
    CheckReviewIdentity(r);
    if(r.manual_revision && r.automatic_alignment)throw std::invalid_argument("manual revision and automatic alignment are exclusive");
    if(r.blend!=BlendMethod::linear_feather && r.blend!=BlendMethod::seam_cut)throw std::invalid_argument("unknown review blend");
    if(r.automatic_alignment && r.automatic_alignment->policy)ValidateStillMergePolicy(*r.automatic_alignment->policy);
    CheckRemakeFromSavedPhotos(r);
    // #400: the fixed composite owns geometry and seam, so nothing else may set them.
    const FixedCompositeCondition* fixed_condition{};
    if(r.fixed_composite){
        if(r.manual_revision || r.automatic_alignment || r.blend!=BlendMethod::linear_feather || !r.fixed_composite->condition || !hash_valid(r.fixed_composite->condition_sha256))
            throw std::invalid_argument("fixed composite review is exclusive and needs the condition and its hash");
        fixed_condition=r.fixed_composite->condition;
        try{ValidateFixedCompositeCondition(*fixed_condition);}
        catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::condition_invalid,error.what());}
    }
    // #405 W4: the lens-aware fixed composite owns geometry and seam too; its profile is the mapping.
    const FixedCompositeConditionV2* lens_condition{};const FixedCompositeProfileBinding* lens_profile{};
    if(r.fixed_composite_lens){
        const auto& lens=*r.fixed_composite_lens;
        if(r.fixed_composite || r.manual_revision || r.automatic_alignment || r.blend!=BlendMethod::linear_feather || !lens.condition || !lens.profile || !hash_valid(lens.condition_sha256))
            throw std::invalid_argument("lens-aware fixed composite review is exclusive and needs the condition, its profile and the condition hash");
        lens_condition=lens.condition;lens_profile=lens.profile;
        try{ValidateFixedCompositeConditionV2(*lens_condition);}
        catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::condition_invalid,error.what());}
        // The binding must be the profile this condition names, for this condition's raster.
        if(lens_profile->profile_file_sha256!=lens_condition->source.profile_file_sha256 || lens_profile->profile_fingerprint_sha256!=lens_condition->source.profile_fingerprint_sha256 ||
            !SameLensRaster(lens_profile->parameters.raster,lens_condition->raster))
            throw FixedCompositeUnavailable(FixedCompositeSkip::profile_differs,"the profile binding is not the one the condition names");
    }
    // #417: the registered fixed composite (condition v3) owns geometry and seam too (CheckRegisteredComposite).
    const FixedCompositeConditionV3* reg_condition{};const FixedCompositeProfileBinding* reg_profile{};
    if(r.fixed_composite_registration){const auto g=CheckRegisteredComposite(r);reg_condition=g.condition;reg_profile=g.profile;}
    // The threads of the mapped composites (and of the registered composite's estimate, layer 2 and gate): the request's count for
    // the registered composite when it names one, otherwise one per hardware thread. The images and records do not depend on it.
    const unsigned review_threads=r.fixed_composite_registration && r.fixed_composite_registration->thread_count?r.fixed_composite_registration->thread_count:
        std::clamp(std::thread::hardware_concurrency(),1u,kSeamBlendMaxThreads);
    ValidateCanonicalPath(r.camera_a_original,"CAM-A");ValidateCanonicalPath(r.camera_b_original,"CAM-B");
    const auto a_path=NormalizedAbsolute(r.camera_a_original),b_path=NormalizedAbsolute(r.camera_b_original),job=NormalizedAbsolute(r.output_directory);
    // Every path the writer opens, creates or moves stays below the Windows path limit; refused before anything is read or created.
    for(const auto& path:{a_path,b_path,job/L"uncalibrated-review.jpg.partial",job/L"uncalibrated-review.jpg",job/L"uncalibrated-review.json.partial",job/L"uncalibrated-review.json"})RequireReviewPathLength(path);
    if(r.manual_revision)RequireReviewPathLength(NormalizedAbsolute(r.manual_revision->parent_report));
    if(r.prior_stages)RequireReviewPathLength(NormalizedAbsolute(r.prior_stages->report));
    if(a_path.parent_path().filename()!=L"CAM-A" || b_path.parent_path().filename()!=L"CAM-B")throw std::invalid_argument("review A/B original paths are not alias-bound");
    V2PathPins pins;
    ValidateReviewDirectoryBeforeRead(job,pins);
    pins.Pin(a_path);pins.Pin(b_path);pins.Pin(job,true);
    LockedReadFile a_file(a_path,false,true),b_file(b_path,false,true);
    if(a_file.SameFileAs(b_file))throw std::invalid_argument("review originals must be distinct physical files");
    ComApartment apartment;auto factory=CreateFactory();
    JpegSnapshot a,b;
    // #417: the registered composite decodes A and B at the same time (DecodeOriginalsTogether). The other paths decode one after the
    // other as before.
    if(r.fixed_composite_registration)DecodeOriginalsTogether(factory.get(),a_file,b_file,a,b);
    else{a=ReadJpegSnapshot(factory.get(),a_file,"review CAM-A",true,ReviewSha256);b=ReadJpegSnapshot(factory.get(),b_file,"review CAM-B",true,ReviewSha256);}
    if(ToLowerHex(a.sha256)!=r.camera_a_sha256 || ToLowerHex(b.sha256)!=r.camera_b_sha256)throw std::invalid_argument("review source hash differs from capture transaction");
    if(a.image.width!=b.image.width || a.image.height!=b.image.height)throw std::invalid_argument("review source dimensions differ");
    const auto width=a.image.width,height=a.image.height;
    // Checked before anything is created: a mismatch keeps only the originals.
    if(fixed_condition){
        if(fixed_condition->orientation!=r.geometry.orientation)
            throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,std::string("condition ")+std::string(MountOrientationName(fixed_condition->orientation))+", capture "+std::string(MountOrientationName(r.geometry.orientation)));
        // The older conditions say both cameras with one orientation, A on the left: a capture turned otherwise side by side is not theirs.
        if(CaptureSideTurns(r)!=SideTurnsOfMount(fixed_condition->orientation))
            throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,"condition quarter turns "+SideTurnsText(SideTurnsOfMount(fixed_condition->orientation))+", capture "+SideTurnsText(CaptureSideTurns(r)));
        if(fixed_condition->source_width!=width || fixed_condition->source_height!=height)
            throw FixedCompositeUnavailable(FixedCompositeSkip::size_differs,"condition "+std::to_string(fixed_condition->source_width)+"x"+std::to_string(fixed_condition->source_height)+", capture "+std::to_string(width)+"x"+std::to_string(height));
    }
    if(lens_condition){
        if(lens_condition->orientation!=r.geometry.orientation)
            throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,std::string("condition ")+std::string(MountOrientationName(lens_condition->orientation))+", capture "+std::string(MountOrientationName(r.geometry.orientation)));
        if(CaptureSideTurns(r)!=SideTurnsOfMount(lens_condition->orientation))
            throw FixedCompositeUnavailable(FixedCompositeSkip::orientation_differs,"condition quarter turns "+SideTurnsText(SideTurnsOfMount(lens_condition->orientation))+", capture "+SideTurnsText(CaptureSideTurns(r)));
        // The profile's camera model fixes the frame its mapping is defined on.
        if(width!=kD810SensorWidthPixels || height!=kD810SensorHeightPixels)
            throw FixedCompositeUnavailable(FixedCompositeSkip::size_differs,"profile frame "+std::to_string(kD810SensorWidthPixels)+"x"+std::to_string(kD810SensorHeightPixels)+", capture "+std::to_string(width)+"x"+std::to_string(height));
    }
    if(reg_condition)CheckRegisteredFrames(*reg_condition,r,width,height);
    auto parameters=ScalePreviewReviewGeometry(r.geometry,width,height);
    std::unique_ptr<LockedReadFile> parent_file;
    if(r.manual_revision){
        const auto& revision=*r.manual_revision;
        const auto parent=LoadSavedStillReview(revision.parent_report);
        if(parent.report_sha256!=revision.parent_report_sha256 || parent.pair_id!=r.pair_id ||
            parent.camera_a_original!=a_path || parent.camera_b_original!=b_path ||
            parent.camera_a_sha256!=r.camera_a_sha256 || parent.camera_b_sha256!=r.camera_b_sha256 ||
            !SameReviewGeometry(parent.geometry,r.geometry))throw std::invalid_argument("restitch parent differs from original pair");
        // Retain the exact parent report through the new report's persistence.
        // A prior validation followed by an unlocked render would allow a
        // changed parent to make the newly saved lineage unusable.
        pins.Pin(parent.report);parent_file=std::make_unique<LockedReadFile>(parent.report,false,true);
        if(ToLowerHex(ReviewSha256(parent_file->ReadAll(256*1024)))!=revision.parent_report_sha256)
            throw std::invalid_argument("restitch parent changed before lock");
        parameters=SimilarityReviewGeometry(revision.x,revision.y,revision.rotation_degrees,revision.scale,width,height);
    }
    // #445: the pair's first composite, whose estimate a remake from the saved photos copies (LoadPriorRegistration).
    std::optional<CaptureRegistration> prior_registration;
    if(r.prior_stages)prior_registration=LoadPriorRegistration(r,*reg_condition,*reg_profile,a_path,b_path,pins,parent_file);
    active();
    // The mapped composite works on the stored pixel order (design 3.7). The cheap check that the seam can be drawn
    // comes first: a seam that cannot be drawn needs no estimate. Nothing but sizes is read from the images here.
    // Before the seam, every output pixel must be shown by A or B (a condition edited by hand can ask for more than the
    // cameras see); the live C refuses the same condition as size-differs, so the JPEG says the same.
    std::optional<MappedFixedSeamInput> lens_pair;
    if(lens_condition){
        try{lens_pair=ScaledDocumentMappedFixedSeamInput(lens_profile->parameters,1.0);}
        catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::seam_outside_overlap,error.what());}
        try{RequireFixedCompositeCoverage(*lens_pair);}
        catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::size_differs,std::string("output not covered by A or B: ")+error.what());}
        try{
            if(!CanRenderMappedFixedSeam(a.image,b.image,*lens_pair,lens_condition->seam.column,kSeamBlendDesign,review_threads))
                throw FixedCompositeUnavailable(FixedCompositeSkip::seam_outside_overlap,"seam column "+std::to_string(lens_condition->seam.column));
        }catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::seam_outside_overlap,error.what());}
    }
    // #417: the registered composite works on the stored order its mapping is defined on: the estimate, layer 2, the level (each
    // candidate through the cheap check), the composite and the gate on it now; then (#437) the photo correction, which may draw the
    // composite again with the estimate's mapping and measure the gate on that one. Only the composite it chose is written, once.
    std::optional<CaptureRegistrationRequest> reg_request;std::optional<PreparedCaptureRegistration> reg_prepared;double reg_milliseconds{};
    if(reg_condition){
        // Once a check has found the deadline passed there is no time left for any stage, whatever the clock says.
        // #463: the originals are in alias order (CAM-A's first); the composite takes the frames in slots, the reference (left) first. For A on the left
        // this is the order they have.
        const auto sided=ToSides(PlacementOfCondition(*reg_condition),std::array<const Image*,2>{&a.image,&b.image});
        auto q=RegisteredCaptureRequestOf(r,*reg_condition,*reg_profile,*sided[0],*sided[1],review_threads,
            [&r,&deadline_passed]{return deadline_passed?0.0:std::chrono::duration<double,std::milli>(r.deadline-std::chrono::steady_clock::now()).count();});
        const auto started=std::chrono::steady_clock::now();
        // Nothing is created before this point, so a refusal here leaves only the originals.
        try{reg_prepared=prior_registration?PrepareCaptureRegistrationFromPrior(q,*prior_registration):PrepareCaptureRegistration(q);}
        catch(const GeometryLevelUnavailable& error){throw FixedCompositeUnavailable(error.SeamCovered()?FixedCompositeSkip::size_differs:FixedCompositeSkip::seam_outside_overlap,error.what());}
        reg_request=std::move(q);
        active();
        // The gate on the composite made first, then the photo correction (formats document 4.15): drawn with the given position, gate,
        // decision, and only when it decides so, drawn with the estimate's mapping, gate, decision. Neither stops the capture: a gate that
        // has no time is not run, a remake that has no time or throws keeps the first composite. Past the deadline nothing more is run
        // (the time left is 0) and the composite made first is written.
        MeasureCaptureRegistrationGate(*reg_request,*reg_prepared);
        ApplyPhotoCorrection(*reg_request,*reg_prepared);
        note_deadline();
        reg_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    }    // Only the decoded copies turn; the locked originals stay byte-identical. The registered composite keeps the stored order.
    // Each original by its own body's count (ReviewTurnsOfBody): the request's placement when it says one, otherwise its orientation.
    const QuarterTurns turns_a=ReviewTurnsOfBody(r.geometry,r.placement,RigBody::cam_a),turns_b=ReviewTurnsOfBody(r.geometry,r.placement,RigBody::cam_b);
    if(!reg_condition){OrientRenderInput(a.image,turns_a);OrientRenderInput(b.image,turns_b);}
    int translation_x=static_cast<int>(parameters.camera_b_to_camera_a[2]),translation_y=static_cast<int>(parameters.camera_b_to_camera_a[5]);
    if(r.manual_revision){translation_x=r.manual_revision->x;translation_y=r.manual_revision->y;}
    std::optional<AutomaticStillAlignment> automatic;double alignment_milliseconds{};
    if(r.automatic_alignment){
        // Starts at the live translation scaled to the still; undetermined
        // keeps exactly that translation and render.
        const auto started=std::chrono::steady_clock::now();
        automatic=DecideStillAlignment(EstimateOverlapSimilarity(a.image,b.image,translation_x,translation_y),r.automatic_alignment->policy);
        alignment_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        if(automatic->similarity){
            // The applied geometry, not the estimate: scale stays 1 unless the
            // policy's scale limit admits it (the estimator checked all fits render).
            const auto applied=AppliedStillAlignment(*automatic);
            parameters=SimilarityReviewGeometry(applied.x,applied.y,applied.rotation_degrees,applied.scale,width,height);
            translation_x=applied.x;translation_y=applied.y;
        }
        active();
    }
    // #405 W4: the scale of this capture on the lens-aware composite. The tiles of the similarity estimator
    // (run on the oriented frames, from the profile's own mapping) are moved to the document and fitted there;
    // the decision is DecideFixedScaleV2's. Then the images go back to the stored order the mapping is defined on.
    std::optional<SavedFixedCompositeLens> lens_record;
    if(lens_condition){
        const auto& c=*lens_condition;const auto& profile=*lens_profile;
        const auto started=std::chrono::steady_clock::now();
        OverlapSimilarityEstimate estimate;int prior_x{},prior_y{};
        // The frames were turned upright above, each by its own count; the prior is turned with them. The prior takes the counts by side, which
        // are the capture's (checked above to be the lens condition's one orientation for both sides, so they equal turns_a and turns_b).
        if(LensEstimatorPrior(profile,CaptureSideTurns(r),width,height,prior_x,prior_y))estimate=EstimateOverlapSimilarity(a.image,b.image,prior_x,prior_y);
        else{estimate.status=OverlapEstimateStatus::undetermined;estimate.reason=SimilarityUndeterminedReason::outside_image;}
        active();
        // Back to the stored order: the inverse of each count (for a half turn the same turn again, as before).
        OrientRenderInput(a.image,turns_a.Inverse());OrientRenderInput(b.image,turns_b.Inverse());
        SavedFixedCompositeLens record;
        record.condition_sha256=r.fixed_composite_lens->condition_sha256;record.profile_file=c.source.profile_file;
        record.profile_file_sha256=profile.profile_file_sha256;record.profile_fingerprint_sha256=profile.profile_fingerprint_sha256;
        if(profile.profile_id && !profile.profile_id->empty())record.profile_id=profile.profile_id;
        record.raster=c.raster;record.seam_column=c.seam.column;record.seam_origin=std::string(FixedSeamOriginName(c.seam.origin));
        record.policy_limit=r.fixed_composite_lens->policy_limit;
        record.estimate_status=estimate.status;record.estimate_reason=estimate.reason;record.wide_search=estimate.wide_search;
        record.tiles_searched=static_cast<unsigned>(estimate.tiles.size());record.tiles_matched=estimate.matched;record.tiles_agreed=estimate.agreed;
        record.scale=DecideFixedScaleV2(c,profile,estimate,width,height);
        if(record.scale.status==FixedScaleStatus::applied){
            // The correction must leave every output pixel shown and the seam (and half the blend) inside the
            // overlap; otherwise it is not applied, and the status says which of the two failed.
            bool covered=true,fits=false;MappedFixedSeamInput scaled;
            try{
                scaled=ScaledDocumentMappedFixedSeamInput(profile.parameters,record.scale.applied_scale);
                try{RequireFixedCompositeCoverage(scaled);}catch(const std::invalid_argument&){covered=false;}
                if(covered)fits=CanRenderMappedFixedSeam(a.image,b.image,scaled,c.seam.column,kSeamBlendDesign,review_threads);
            }
            catch(const std::invalid_argument&){fits=false;}
            if(fits)lens_pair=std::move(scaled);
            else{record.scale.status=covered?FixedScaleStatus::seam_outside_overlap:FixedScaleStatus::output_uncovered;record.scale.applied_scale=1;}
        }
        alignment_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        lens_record=std::move(record);
    }
    // #400: geometry and seam from the fixed condition. The similarity estimate
    // is kept as a diagnostic; only its scale-only reduction may change B, and
    // only inside the condition's limit (the policy file never decides).
    std::optional<SavedFixedComposite> fixed_record;
    if(fixed_condition){
        const auto& c=*fixed_condition;
        // The cheap check first: a seam that cannot be drawn needs no estimate.
        parameters=FixedCompositeRenderParameters(c);
        if(!CanRenderFixedSeam(a.image,b.image,parameters,c.seam.column,kSeamBlendDesign,review_threads))
            throw FixedCompositeUnavailable(FixedCompositeSkip::seam_outside_overlap,"seam column "+std::to_string(c.seam.column));
        const auto started=std::chrono::steady_clock::now();
        const auto estimate=EstimateOverlapSimilarity(a.image,b.image,c.mapping.translation_x,c.mapping.translation_y);
        active();
        SavedFixedComposite record;
        record.condition_sha256=r.fixed_composite->condition_sha256;record.seam_column=c.seam.column;
        record.seam_origin=std::string(FixedSeamOriginName(c.seam.origin));record.policy_limit=r.fixed_composite->policy_limit;
        record.scale=DecideFixedScale(c,estimate);record.diagnostic=MakeFixedSimilarityDiagnostic(estimate);
        alignment_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        if(record.scale.status==FixedScaleStatus::applied){
            bool fits=false;render::PairRenderParameters scaled{};
            try{scaled=FixedCompositeScaledGeometry(c,record.scale.applied_scale);fits=CanRenderFixedSeam(a.image,b.image,scaled,c.seam.column,kSeamBlendDesign,review_threads);}
            catch(const std::invalid_argument&){fits=false;}
            if(fits)parameters=scaled;
            else{record.scale.status=FixedScaleStatus::seam_outside_overlap;record.scale.applied_scale=1;}
        }
        translation_x=c.mapping.translation_x;translation_y=c.mapping.translation_y;
        fixed_record=std::move(record);
    }
    // #368: the seam cut replaces only the mixing; geometry and crop are the same.
    std::optional<SeamBlendRecord> seam;double blend_milliseconds{};render::PairRenderResult rendered;
    if(reg_prepared){
        rendered.image=std::move(reg_prepared->composite.image);seam=std::move(reg_prepared->composite.record);
        alignment_milliseconds=reg_milliseconds-reg_prepared->milliseconds.composite.value_or(0);blend_milliseconds=reg_prepared->milliseconds.composite.value_or(0);
        if(rendered.image.width!=reg_condition->raster.width_pixels || rendered.image.height!=reg_condition->raster.height_pixels)throw std::runtime_error("registered composite is not the size of the condition's raster");
    }    else if(lens_record){
        const auto started=std::chrono::steady_clock::now();
        SeamBlendResult fixed;
        // Nothing is created before this point, so a refusal here leaves only the originals.
        try{fixed=RenderMappedFixedSeam(a.image,b.image,*lens_pair,lens_condition->seam.column,kSeamBlendDesign,kColorMatchFeathered,review_threads);}
        catch(const std::invalid_argument& error){throw FixedCompositeUnavailable(FixedCompositeSkip::size_differs,error.what());}
        blend_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        // The raster is fixed by the condition: the output is never another size.
        if(fixed.image.width!=lens_condition->raster.width_pixels || fixed.image.height!=lens_condition->raster.height_pixels)throw std::runtime_error("lens-aware composite is not the size of the condition's raster");
        rendered.image=std::move(fixed.image);seam=std::move(fixed.record);
    }else if(fixed_record){
        const auto started=std::chrono::steady_clock::now();
        auto fixed=RenderPairFixedSeam(a.image,b.image,parameters,fixed_record->seam_column,kSeamBlendDesign,kColorMatchFeathered,review_threads);
        blend_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        rendered.image=std::move(fixed.image);seam=std::move(fixed.record);
    }else if(r.blend==BlendMethod::seam_cut){
        const auto started=std::chrono::steady_clock::now();auto cut=RenderPairSeamCut(a.image,b.image,parameters,kSeamBlendDesign);
        blend_milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
        rendered.image=std::move(cut.image);seam=std::move(cut.record);
    }else rendered=render::RenderPair(a.image,b.image,parameters);
    // The registered composite's gate and photo correction have run on the originals: nothing reads their pixels from here on.
    a.image={};b.image={};
    active();
    ReserveNewReviewDirectory(job,pins);
    const auto partial=job/L"uncalibrated-review.jpg.partial",final=job/L"uncalibrated-review.jpg";
    if(const auto raster_hook=before_review_jpeg_raster_hook.load(std::memory_order_acquire))raster_hook(rendered.image);
    const auto encoded=EncodeReview(factory.get(),rendered.image,partial);
    const auto output_width=rendered.image.width,output_height=rendered.image.height;rendered.image={};
    InvokeTestHook(before_partial_flush_hook);active();FlushGeneratedPartial(partial,true,&encoded);active();
    {
        LockedReadFile candidate(partial,true,true);candidate.ValidateIdentity(encoded);
        const auto bytes=candidate.ReadAll();
        if(ReviewSha256(bytes)!=encoded.sha256 || bytes.size()!=encoded.size)throw std::runtime_error("review partial changed");
        const auto dimensions=ValidateJpegDimensions(factory.get(),bytes,"review partial",true);
        if(dimensions.width!=output_width || dimensions.height!=output_height)throw std::runtime_error("review partial dimensions changed");
        active();candidate.RenameToWithoutReplace(final);
    }
    StillReviewResult result;result.jpeg=final;result.report=job/L"uncalibrated-review.json";
    result.width=output_width;result.height=output_height;result.sha256=ToLowerHex(encoded.sha256);
    {
        LockedReadFile saved(final,false,true);auto decoded=ReadJpegSnapshot(factory.get(),saved,"saved review",true,ReviewSha256);
        if(decoded.sha256!=encoded.sha256 || decoded.compressed.size()!=encoded.size || decoded.image.width!=output_width || decoded.image.height!=output_height)
            throw std::runtime_error("saved review verification failed");
        const auto divisor=std::max(1u,(std::max(output_width,output_height)+1199)/1200);
        result.thumbnail={output_width/divisor,output_height/divisor,{}};
        result.thumbnail.bgr.resize(static_cast<size_t>(result.thumbnail.width)*result.thumbnail.height*3);
        for(unsigned y=0;y<result.thumbnail.height;++y)for(unsigned x=0;x<result.thumbnail.width;++x){
            const auto source=(static_cast<size_t>(y*divisor)*output_width+x*divisor)*3,target=(static_cast<size_t>(y)*result.thumbnail.width+x)*3;
            std::copy_n(decoded.image.bgr.data()+source,3,result.thumbnail.bgr.data()+target);
        }
        ValidateSnapshotHash(decoded,saved,"saved review",ReviewSha256);
    }
    // The composite JPEG is saved and verified. The deadline does not undo it, for any review: no check after this point stops the
    // writer. A window that closes meanwhile is noted (StillReviewResult::deadline_passed) and the report is still written, so that
    // the JPEG never stays without one.
    InvokeTestHook(after_review_jpeg_hook);note_deadline();
    // #417: the report's record of the registered composite (its gate and the photo correction were measured before the JPEG).
    std::optional<SavedFixedCompositeRegistration> reg_record;
    if(reg_prepared){
        const auto& c=*reg_condition;
        RegistrationRecordIdentity id;
        id.condition_sha256=r.fixed_composite_registration->condition_sha256;id.condition_sequence=c.revision.sequence;id.profile_file=c.source.profile_file;
        id.profile_file_sha256=reg_profile->profile_file_sha256;id.profile_fingerprint_sha256=reg_profile->profile_fingerprint_sha256;
        if(reg_profile->profile_id && !reg_profile->profile_id->empty())id.profile_id=reg_profile->profile_id;
        id.seam_origin=std::string(FixedSeamOriginName(c.seam.origin));
        reg_record=RecordOfCapture(id,*reg_request,*reg_prepared,[](const std::vector<unsigned char>& v){return ToLowerHex(ReviewSha256(v));});
    }    ValidateSnapshotHash(a,a_file,"review CAM-A",ReviewSha256);ValidateSnapshotHash(b,b_file,"review CAM-B",ReviewSha256);note_deadline();
    std::ostringstream report;
    report.imbue(std::locale::classic());report<<std::setprecision(17);
    const bool similarity=r.manual_revision && (r.manual_revision->rotation_degrees!=0 || r.manual_revision->scale!=1);
    // The placement this composite was made with (rig_placement.hpp). Absent in the request means the placement of the condition used,
    // so a condition with a camera on the other side still has its layout in the report; only reports of a registered composite have one.
    // PlacementInReportOf is the one rule; a remake was checked against its first composite's with it (LoadPriorRegistration).
    const std::optional<CompositePlacement> composite_placement=reg_record?PlacementInReportOf(r,*reg_condition):std::nullopt;
    const bool placement_in_report=composite_placement.has_value();
    const char* schema=reg_record?(placement_in_report?"a0.uncalibrated-still-review.v14":"a0.uncalibrated-still-review.v13"):lens_record?"a0.uncalibrated-still-review.v7":fixed_record?"a0.uncalibrated-still-review.v6":automatic?"a0.uncalibrated-still-review.v5":similarity?"a0.uncalibrated-still-review.v3":r.manual_revision?"a0.uncalibrated-still-review.v2":"a0.uncalibrated-still-review.v1";
    report<<"{\"schema\":\""<<schema<<"\",\"pairId\":\""<<r.pair_id
        <<"\",\"state\":\"UncalibratedReviewReady\",\"productQualityAccepted\":false,\"physicalScaleVerified\":false,\"liveToStillFieldOfViewVerified\":false,\"automaticRetryCount\":0,\"inputs\":["
        <<"{\"alias\":\"CAM-A\",\"path\":\""<<ReviewPathJson(a_path)<<"\",\"sha256\":\""<<r.camera_a_sha256<<"\",\"bytes\":"<<a.compressed.size()<<"},"
        <<"{\"alias\":\"CAM-B\",\"path\":\""<<ReviewPathJson(b_path)<<"\",\"sha256\":\""<<r.camera_b_sha256<<"\",\"bytes\":"<<b.compressed.size()<<"}],"
        <<"\"previewGeometry\":{\"width\":"<<r.geometry.width<<",\"height\":"<<r.geometry.height<<",\"overlap\":"<<r.geometry.overlap<<",\"vertical\":"<<r.geometry.vertical<<",\"revision\":"<<r.geometry.revision<<"},";
    // Absent means normal, so normal reports keep their previous bytes. A v14 report writes the layout in its place.
    if(placement_in_report){
        const auto& p=*composite_placement;
        report<<"\"rigLayout\":"<<RigPlacementJson(p.placement)<<",\"provisionalCondition\":"<<(p.provisional?"true":"false")
            <<",\"parentConditionSha256\":";
        if(p.parent_condition_sha256)report<<'"'<<*p.parent_condition_sha256<<'"';else report<<"null";
        report<<",\"rigLayoutRecordUnreadable\":"<<(p.layout_record_unreadable?"true":"false")<<",";
    }else if(r.geometry.orientation!=MountOrientation::normal)report<<"\"mountOrientation\":\""<<MountOrientationName(r.geometry.orientation)<<"\",";
    report<<"\"sourceDimensions\":{\"width\":"<<width<<",\"height\":"<<height<<"},";
    // The lens-aware mapping is the profile's: no translation (v7).
    if(!lens_record && !reg_record)report<<"\"translation\":{\"x\":"<<translation_x<<",\"y\":"<<translation_y<<"},";
    report<<"\"output\":{\"path\":\"uncalibrated-review.jpg\",\"width\":"<<output_width<<",\"height\":"<<output_height<<",\"bytes\":"<<encoded.size<<",\"sha256\":\""<<result.sha256<<"\"}";
    if(r.manual_revision)report<<",\"geometryBasis\":\""<<(similarity?"manual-still-similarity":"manual-still-pixels")<<"\",\"parentReview\":{\"path\":\""<<ReviewPathJson(NormalizedAbsolute(r.manual_revision->parent_report))<<"\",\"sha256\":\""<<r.manual_revision->parent_report_sha256<<"\"}";
    if(similarity)report<<",\"adjustment\":{\"anchor\":\"image-center\",\"rotationDegrees\":"<<r.manual_revision->rotation_degrees<<",\"scale\":"<<r.manual_revision->scale<<"},\"crop\":{\"left\":"<<parameters.crop.left<<",\"top\":"<<parameters.crop.top<<",\"right\":"<<parameters.crop.right<<",\"bottom\":"<<parameters.crop.bottom<<"}";
    if(automatic){
        const auto& m=*automatic;
        report<<",\"geometryBasis\":\""<<StillAlignmentBasis(m)<<"\"";
        // adjustment: the rotation and scale actually applied; the estimate
        // stays in automaticAlignment.similarity.
        if(m.decision==StillAlignmentDecision::corrected){const auto applied=AppliedStillAlignment(m);
            report<<",\"adjustment\":{\"anchor\":\"image-center\",\"rotationDegrees\":"<<applied.rotation_degrees<<",\"scale\":"<<applied.scale<<"},\"crop\":{\"left\":"<<parameters.crop.left<<",\"top\":"<<parameters.crop.top<<",\"right\":"<<parameters.crop.right<<",\"bottom\":"<<parameters.crop.bottom<<"}";}
        report<<",\"automaticAlignment\":{\"estimator\":\"a0.overlap-similarity.v2\",\"status\":\""<<OverlapEstimateStatusCode(m.status)<<"\",\"reason\":\""<<SimilarityUndeterminedReasonCode(m.reason)
            <<"\",\"initialPosition\":\""<<(m.wide_search?"still-wide-search":"live-preview")<<"\",\"tiles\":{\"searched\":"<<m.tiles_searched<<",\"matched\":"<<m.tiles_matched<<",\"agreed\":"<<m.tiles_agreed<<"},\"similarity\":";
        if(m.similarity)report<<"{\"x\":"<<m.similarity->x<<",\"y\":"<<m.similarity->y<<",\"rotationDegrees\":"<<m.similarity->rotation_degrees<<",\"scale\":"<<m.similarity->scale<<"},\"rigid\":{\"x\":"<<m.rigid->x<<",\"y\":"<<m.rigid->y
            <<"},\"translationOnly\":{\"x\":"<<m.translation_x<<",\"y\":"<<m.translation_y
            <<"},\"residualPixels\":{\"similarityRms\":"<<m.similarity_residual.rms<<",\"similarityMax\":"<<m.similarity_residual.maximum<<",\"rigidRms\":"<<m.rigid_residual.rms<<",\"rigidMax\":"<<m.rigid_residual.maximum
            <<",\"translationOnlyRms\":"<<m.translation_residual.rms<<",\"translationOnlyMax\":"<<m.translation_residual.maximum<<"}";
        else report<<"null,\"rigid\":null,\"translationOnly\":null,\"residualPixels\":null";
        report<<",\"decision\":\""<<StillAlignmentDecisionCode(m.decision)<<"\",\"scaleDecision\":\""<<StillScaleDecisionCode(m.scale_decision)<<"\",\"warnings\":[";
        bool first=true;for(const auto w:StillAlignmentWarnings(m)){report<<(first?"":",")<<'"'<<w<<'"';first=false;}
        report<<"],\"policy\":";
        const auto optional=[&](const std::optional<double>& v){if(v)report<<*v;else report<<"null";};
        if(m.policy){report<<"{\"sha256\":\""<<m.policy->sha256<<"\",\"rotationAutoCorrectionMaxDegrees\":"<<m.policy->rotation_max_degrees<<",\"scaleAutoCorrectionMaxPercent\":";
            optional(m.policy->scale_max_percent);report<<",\"similarityResidualMaxWarningPixels\":";optional(m.policy->residual_max_pixels);report<<"}";
        }else report<<"null";
        report<<"}";
    }
    if(reg_record){report<<",\"geometryBasis\":\"fixed-composite-registration\",\"fixedCompositeRegistration\":"<<FixedCompositeRegistrationJson(*reg_record,RegistrationReportFormat::v13,
            placement_in_report?composite_placement->placement:RigPlacement{});WriteFixedSeamBlendJson(report,*seam);
        report<<",\"warnings\":"<<RegistrationWarningsJson(reg_record->warnings)<<",\"assessment\":"<<RegistrationAssessmentJson(reg_record->assessment);}
    else if(lens_record){report<<",\"geometryBasis\":\"fixed-composite-lens\"";WriteFixedCompositeLensJson(report,*lens_record);WriteFixedSeamBlendJson(report,*seam);}
    else if(fixed_record){report<<",\"geometryBasis\":\"fixed-composite\",\"adjustment\":{\"anchor\":\"image-center\",\"rotationDegrees\":"<<fixed_condition->mapping.rotation_degrees<<",\"scale\":"<<fixed_condition->mapping.scale<<"},\"crop\":{\"left\":"<<parameters.crop.left<<",\"top\":"<<parameters.crop.top<<",\"right\":"<<parameters.crop.right<<",\"bottom\":"<<parameters.crop.bottom<<"}";
        WriteFixedCompositeJson(report,*fixed_record,fixed_condition->mapping.translation_x,fixed_condition->mapping.translation_y,fixed_condition->mapping.rotation_degrees,fixed_condition->mapping.scale);WriteFixedSeamBlendJson(report,*seam);}
    else if(seam)WriteSeamBlendJson(report,*seam);
    report<<"}";
    const auto document=report.str();const std::vector<std::uint8_t> report_bytes(document.begin(),document.end());
    const auto report_partial=job/L"uncalibrated-review.json.partial";note_deadline();WriteBytesToNewFile(report_partial,report_bytes);
    {LockedReadFile saved(report_partial,true,true);if(saved.ReadAll()!=report_bytes)throw std::runtime_error("review report partial changed");note_deadline();saved.RenameToWithoutReplace(result.report);}
    {LockedReadFile saved(result.report,false,true);if(saved.ReadAll()!=report_bytes)throw std::runtime_error("review report reread failed");}
    result.automatic=std::move(automatic);result.alignment_milliseconds=alignment_milliseconds;
    result.blend=std::move(seam);result.fixed_composite=std::move(fixed_record);result.fixed_composite_lens=std::move(lens_record);result.blend_milliseconds=blend_milliseconds;
    result.fixed_composite_registration=std::move(reg_record);if(reg_prepared)result.registration_milliseconds=reg_prepared->milliseconds;
    // Both files are final. A deadline that closes from here on is reported to the caller, never turned into a failure.
    InvokeTestHook(before_review_return_hook);note_deadline();
    result.deadline_passed=deadline_passed;
    return result;
}
// ---- The preview of a remake from the saved photos (still_review.hpp) ----
struct RemakePreviewSource {
    Image camera_a,camera_b;                        // the originals as stored (the registered composite's order)
    CaptureRegistration prior;                      // the first composite's registration: stages 1 to 3
    // What the source was checked against; a drawing's request must name the same.
    std::filesystem::path camera_a_original,camera_b_original,prior_report;
    std::string camera_a_sha256,camera_b_sha256,pair_id,prior_report_sha256,condition_sha256,profile_file_sha256,profile_fingerprint_sha256;
    PreviewReviewGeometry geometry;
    std::uint32_t width{},height{},seam_column{};   // the condition's raster and seam
    std::uint32_t load_ms{};
};
namespace {
std::uint32_t PreviewMilliseconds(std::chrono::steady_clock::time_point from,std::chrono::steady_clock::time_point to){
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(to-from).count();
    return static_cast<std::uint32_t>(std::clamp<long long>(ms,0,std::numeric_limits<std::uint32_t>::max()));
}
// Runs one step of the preview: an exception it throws becomes RemakePreviewUnavailable with the step's failure (std::bad_alloc: memory).
// The detail is the step's own text: no path or value of the request is passed on.
template<class F> auto PreviewStep(RemakePreviewFailure failure,const char* detail,F&& step)->decltype(step()){
    try{return step();}
    catch(const RemakePreviewUnavailable&){throw;}
    catch(const std::bad_alloc&){throw RemakePreviewUnavailable(RemakePreviewFailure::memory,"remake preview: out of memory");}
    catch(...){throw RemakePreviewUnavailable(failure,detail);}
}
// The request of a preview: a remake from the saved photos that the writer takes (the checks it makes before reading anything).
RegisteredComposite CheckRemakePreviewRequest(const StillReviewRequest& r){
    if(!r.prior_stages || !r.fixed_composite_registration)throw std::invalid_argument("the preview is of a remake from the saved photos");
    CheckReviewIdentity(r);
    CheckRemakeFromSavedPhotos(r);
    const auto g=CheckRegisteredComposite(r);
    // The condition's orientation is the request's (the frames' size is checked once they are read).
    if(g.condition->orientation!=r.geometry.orientation)throw std::invalid_argument("the condition's orientation is not the request's");
    // And side by side: a request that says its placement was turned as the condition was (CheckRegisteredFrames checks the whole placement).
    if(r.placement && SideTurnsOf(r.placement->placement)!=SideTurnsOfCondition(*g.condition))
        throw std::invalid_argument("the condition's quarter turns are not the request's");
    return g;
}
}
std::shared_ptr<const RemakePreviewSource> LoadRemakePreviewSource(const StillReviewRequest& r){
    const auto started=std::chrono::steady_clock::now();
    struct Request {RegisteredComposite g;std::filesystem::path a_path,b_path,prior_report;};
    const auto request=PreviewStep(RemakePreviewFailure::internal,"remake preview: the request is not a remake the writer takes",[&]{
        Request out;out.g=CheckRemakePreviewRequest(r);
        ValidateCanonicalPath(r.camera_a_original,"CAM-A");ValidateCanonicalPath(r.camera_b_original,"CAM-B");
        out.a_path=NormalizedAbsolute(r.camera_a_original);out.b_path=NormalizedAbsolute(r.camera_b_original);out.prior_report=NormalizedAbsolute(r.prior_stages->report);
        for(const auto& path:{out.a_path,out.b_path,out.prior_report})RequireReviewPathLength(path);
        if(out.a_path.parent_path().filename()!=L"CAM-A" || out.b_path.parent_path().filename()!=L"CAM-B")throw std::invalid_argument("review A/B original paths are not alias-bound");
        return out;
    });
    auto source=PreviewStep(RemakePreviewFailure::internal,"remake preview: the source cannot be made",[]{return std::make_shared<RemakePreviewSource>();});
    // The originals and the first composite's report, as the writer reads them: pinned and locked while they are read, the originals decoded
    // together and checked against their SHA-256, the report loaded, matched and checked against its SHA-256. Nothing stays locked after.
    PreviewStep(RemakePreviewFailure::photos_changed,"remake preview: an original or the first composite's report is not the one the request names",[&]{
        const auto& g=request.g;
        V2PathPins pins;
        pins.Pin(request.a_path);pins.Pin(request.b_path);
        LockedReadFile a_file(request.a_path,false,true),b_file(request.b_path,false,true);
        if(a_file.SameFileAs(b_file))throw std::invalid_argument("review originals must be distinct physical files");
        ComApartment apartment;auto factory=CreateFactory();
        JpegSnapshot a,b;
        DecodeOriginalsTogether(factory.get(),a_file,b_file,a,b);
        if(ToLowerHex(a.sha256)!=r.camera_a_sha256 || ToLowerHex(b.sha256)!=r.camera_b_sha256)throw std::invalid_argument("review source hash differs from capture transaction");
        if(a.image.width!=b.image.width || a.image.height!=b.image.height)throw std::invalid_argument("review source dimensions differ");
        CheckRegisteredFrames(*g.condition,r,a.image.width,a.image.height);
        std::unique_ptr<LockedReadFile> parent_file;
        source->prior=LoadPriorRegistration(r,*g.condition,*g.profile,request.a_path,request.b_path,pins,parent_file);
        ValidateSnapshotHash(a,a_file,"review CAM-A",ReviewSha256);ValidateSnapshotHash(b,b_file,"review CAM-B",ReviewSha256);
        source->camera_a=std::move(a.image);source->camera_b=std::move(b.image);
    });
    PreviewStep(RemakePreviewFailure::internal,"remake preview: the source cannot be made",[&]{
        const auto& g=request.g;const auto& f=*r.fixed_composite_registration;
        source->camera_a_original=request.a_path;source->camera_b_original=request.b_path;source->prior_report=request.prior_report;
        source->camera_a_sha256=r.camera_a_sha256;source->camera_b_sha256=r.camera_b_sha256;source->pair_id=r.pair_id;
        source->prior_report_sha256=r.prior_stages->report_sha256;source->condition_sha256=f.condition_sha256;
        source->profile_file_sha256=g.profile->profile_file_sha256;source->profile_fingerprint_sha256=g.profile->profile_fingerprint_sha256;
        source->geometry=r.geometry;
        source->width=g.condition->raster.width_pixels;source->height=g.condition->raster.height_pixels;source->seam_column=g.condition->seam.column;
        source->load_ms=PreviewMilliseconds(started,std::chrono::steady_clock::now());
    });
    return source;
}
RemakePreviewSourceShape DescribeRemakePreviewSource(const RemakePreviewSource& source){
    return {source.width,source.height,source.seam_column,static_cast<std::uint64_t>(source.camera_a.bgr.size())+source.camera_b.bgr.size()};
}
RemakePreviewDrawing DrawRemakePreview(const RemakePreviewSource& s,const StillReviewRequest& r,std::span<const RasterRect> rects,unsigned thread_count){
    const auto g=PreviewStep(RemakePreviewFailure::internal,"remake preview: the request is not the one the source was loaded for",[&]{
        const auto checked=CheckRemakePreviewRequest(r);
        if(thread_count<1 || thread_count>kSeamBlendMaxThreads)throw std::invalid_argument("remake preview: thread count must be 1..256");
        const auto& f=*r.fixed_composite_registration;
        if(NormalizedAbsolute(r.camera_a_original)!=s.camera_a_original || NormalizedAbsolute(r.camera_b_original)!=s.camera_b_original ||
            NormalizedAbsolute(r.prior_stages->report)!=s.prior_report || r.camera_a_sha256!=s.camera_a_sha256 || r.camera_b_sha256!=s.camera_b_sha256 ||
            r.pair_id!=s.pair_id || r.prior_stages->report_sha256!=s.prior_report_sha256 || f.condition_sha256!=s.condition_sha256 ||
            checked.profile->profile_file_sha256!=s.profile_file_sha256 || checked.profile->profile_fingerprint_sha256!=s.profile_fingerprint_sha256 ||
            !SameReviewGeometry(r.geometry,s.geometry) || checked.condition->raster.width_pixels!=s.width || checked.condition->raster.height_pixels!=s.height ||
            checked.condition->seam.column!=s.seam_column)
            throw std::invalid_argument("remake preview: the request is not the one the source was loaded for");
        return checked;
    });
    RemakePreviewDrawing drawing;
    drawing.times.load_ms=s.load_ms;
    PreviewStep(RemakePreviewFailure::internal,"remake preview: the position or a rectangle cannot be drawn",[&]{
        // The remake's own request of the capture (no deadline), stage 4 by the remake's own function, then the mixing of stage 5 as
        // RenderMappedFixedSeam measures it, drawn in the rectangles only. No gate, no photo correction.
        const auto sided=ToSides(PlacementOfCondition(*g.condition),std::array<const Image*,2>{&s.camera_a,&s.camera_b});
        const auto q=RegisteredCaptureRequestOf(r,*g.condition,*g.profile,*sided[0],*sided[1],thread_count,{});
        const auto t0=std::chrono::steady_clock::now();
        const auto level=PrepareCaptureLevelFromPrior(q,s.prior);
        const auto t1=std::chrono::steady_clock::now();
        const auto plan=PlanMappedFixedSeam(*sided[0],*sided[1],level.mapped,q.estimator.geometry.seam_column,q.blend,kColorMatchFeathered,thread_count);
        const auto t2=std::chrono::steady_clock::now();
        drawing.regions.reserve(rects.size());
        for(const auto& rect:rects)drawing.regions.push_back(ComposeMappedFixedSeamRegion(plan,*sided[0],*sided[1],level.mapped,rect,thread_count));
        const auto t3=std::chrono::steady_clock::now();
        drawing.times.level_ms=PreviewMilliseconds(t0,t1);drawing.times.plan_ms=PreviewMilliseconds(t1,t2);drawing.times.region_ms=PreviewMilliseconds(t2,t3);
        // The remake may draw again with the estimate's mapping (ApplyPhotoCorrection) only for a position of this condition not set by hand,
        // with a lower limit the decision takes (PhotoCorrectionLowerLimitOf, the one read of the caller's declaration).
        const auto& c=level.capture;
        drawing.level=c.level.level;drawing.mapping=c.level.mapping;
        const bool given=c.confirmed_position && !q.condition_sha256.empty() && c.confirmed_position->condition_sha256==q.condition_sha256;
        const auto minimum=PhotoCorrectionLowerLimitOf(q);
        drawing.photo_correction_may_differ=given && c.confirmed_position->source!=ConfirmedPositionSource::manual && minimum &&
            photo_correction::IsUsableMinimumDifference(*minimum);
    });
    return drawing;
}
StillBlendComparison CompareStillReviewBlends(const SavedStillReview& review,const std::filesystem::path& prefix,std::uint32_t crop_width,std::uint32_t crop_height){
    if(!crop_width || !crop_height)throw std::invalid_argument("comparison crop is empty");
    if(review.fixed_composite_lens || review.fixed_composite_registration)throw std::invalid_argument("the blend comparison re-renders a similarity placement; a lens-aware or registered review has none");
    const auto sources=LoadStillReviewSources(review);
    const auto parameters=SavedStillReviewRenderParameters(review);
    StillBlendComparison c;const auto since=[](auto started){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();};
    auto started=std::chrono::steady_clock::now();auto feather=render::RenderPair(sources[0],sources[1],parameters).image;c.feather_milliseconds=since(started);
    started=std::chrono::steady_clock::now();auto cut=RenderPairSeamCut(sources[0],sources[1],parameters,kSeamBlendDesign);c.seam_milliseconds=since(started);
    if(feather.width!=review.width || feather.height!=review.height)throw std::runtime_error("comparison canvas differs from the saved review");
    c.probes=ProbeSeamDisplacement(sources[0],sources[1],parameters,cut.record.seam_x,128,32,std::max(1u,feather.height/24));
    const auto name=[&](const wchar_t* suffix){auto path=prefix;path+=suffix;return path;};
    for(const auto* suffix:{L"-feather.jpg",L"-seam.jpg",L"-feather-crop.jpg",L"-seam-crop.jpg"})RequireReviewPathLength(NormalizedAbsolute(name(suffix)));
    ComApartment apartment;auto factory=CreateFactory();
    c.feather_matches_saved=ToLowerHex(EncodeReview(factory.get(),feather,name(L"-feather.jpg")).sha256)==review.jpeg_sha256;
    (void)EncodeReview(factory.get(),cut.image,name(L"-seam.jpg"));
    c.crop_width=std::min(crop_width,feather.width);c.crop_height=std::min(crop_height,feather.height);
    const auto middle=feather.height/2,center=cut.record.seam_x[middle];
    c.crop_left=std::min(center>c.crop_width/2?center-c.crop_width/2:0u,feather.width-c.crop_width);c.crop_top=std::min(middle>c.crop_height/2?middle-c.crop_height/2:0u,feather.height-c.crop_height);
    const auto crop=[&](const Image& from){
        Image out{c.crop_width,c.crop_height,std::vector<std::uint8_t>(static_cast<size_t>(c.crop_width)*c.crop_height*3)};
        for(unsigned y=0;y<c.crop_height;++y)std::copy_n(from.bgr.data()+(static_cast<size_t>(c.crop_top+y)*from.width+c.crop_left)*3,static_cast<size_t>(c.crop_width)*3,out.bgr.data()+static_cast<size_t>(y)*c.crop_width*3);
        return out;
    };
    auto feather_crop=crop(feather),seam_crop=crop(cut.image);
    (void)EncodeReview(factory.get(),feather_crop,name(L"-feather-crop.jpg"));(void)EncodeReview(factory.get(),seam_crop,name(L"-seam-crop.jpg"));
    c.seam=std::move(cut.record);return c;
}
}
