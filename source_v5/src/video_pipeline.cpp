#include "smartcoder/video_pipeline.hpp"

#include "smartcoder/bitrate_controller.hpp"
#include "smartcoder/detector.hpp"
#include "smartcoder/detector_factory.hpp"
#include "smartcoder/metrics_logger.hpp"
#include "smartcoder/roi_qp.hpp"
#include "smartcoder/yuv_overlay.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
#include <libavutil/error.h>
#include <libavutil/opt.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

#include <opencv2/core.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace smartcoder {
namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point begin, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - begin).count();
}

std::string ffmpeg_error(int error_code) {
    char buffer[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(error_code, buffer, sizeof(buffer));
    return buffer;
}

void check_ffmpeg(int result, const std::string& operation) {
    if (result < 0) {
        throw std::runtime_error(operation + ": " + ffmpeg_error(result));
    }
}

bool valid_rational(AVRational value) {
    return value.num > 0 && value.den > 0;
}

bool has_dynamic_bitrate(PipelineStage stage) {
    return stage == PipelineStage::Dynamic ||
           stage == PipelineStage::Hybrid;
}

bool has_roi_qp(PipelineStage stage) {
    return stage == PipelineStage::Roi ||
           stage == PipelineStage::Hybrid;
}

std::int64_t initial_bitrate(const PipelineOptions& options) {
    switch (options.stage) {
    case PipelineStage::Fixed:
        return options.fixed_bitrate_bps;
    case PipelineStage::Detect:
        return options.high_bitrate_bps;
    case PipelineStage::Dynamic:
        return options.low_bitrate_bps;
    case PipelineStage::Roi:
        return options.fixed_bitrate_bps;
    case PipelineStage::Hybrid:
        return options.low_bitrate_bps;
    }
    return options.low_bitrate_bps;
}

BitrateControllerConfig controller_config(const PipelineOptions& options) {
    const std::int64_t controller_low = has_dynamic_bitrate(options.stage)
        ? options.low_bitrate_bps
        : std::max<std::int64_t>(
              1,
              std::min(options.low_bitrate_bps, options.high_bitrate_bps - 1));
    return BitrateControllerConfig{
        controller_low,
        options.high_bitrate_bps,
        options.enter_hits,
        options.enter_window,
        options.exit_misses
    };
}

float maximum_score(const std::vector<Detection>& detections) {
    float result = 0.0F;
    for (const Detection& detection : detections) {
        result = std::max(result, detection.score);
    }
    return result;
}

} // namespace

struct VideoPipeline::Impl {
    explicit Impl(PipelineOptions value)
        : options(std::move(value)),
          bitrate_controller(controller_config(options)),
          metrics(options.metrics_path) {
    }

    ~Impl() {
        if (input_packet) {
            av_packet_free(&input_packet);
        }
        if (encoded_packet) {
            av_packet_free(&encoded_packet);
        }
        if (high_encoded_packet) {
            av_packet_free(&high_encoded_packet);
        }
        if (decoded_frame) {
            av_frame_free(&decoded_frame);
        }
        if (yuv_frame) {
            av_frame_free(&yuv_frame);
        }
        if (to_yuv) {
            sws_freeContext(to_yuv);
        }
        if (to_bgr) {
            sws_freeContext(to_bgr);
        }
        if (decoder_context) {
            avcodec_free_context(&decoder_context);
        }
        if (encoder_context) {
            avcodec_free_context(&encoder_context);
        }
        if (high_encoder_context) {
            avcodec_free_context(&high_encoder_context);
        }
        if (input_format) {
            avformat_close_input(&input_format);
        }
        if (output_format) {
            if (output_io_opened && output_format->pb) {
                avio_closep(&output_format->pb);
            }
            avformat_free_context(output_format);
            output_format = nullptr;
        }
    }

    void open_input() {
        check_ffmpeg(
            avformat_open_input(
                &input_format,
                options.input_path.c_str(),
                nullptr,
                nullptr),
            "open input");
        check_ffmpeg(
            avformat_find_stream_info(input_format, nullptr),
            "read input stream information");

        const int best_stream = av_find_best_stream(
            input_format,
            AVMEDIA_TYPE_VIDEO,
            -1,
            -1,
            nullptr,
            0);
        check_ffmpeg(best_stream, "find input video stream");
        input_video_index = best_stream;
        input_video_stream = input_format->streams[input_video_index];

        const AVCodec* decoder =
            avcodec_find_decoder(input_video_stream->codecpar->codec_id);
        if (!decoder) {
            throw std::runtime_error("no decoder found for input video");
        }

        decoder_context = avcodec_alloc_context3(decoder);
        if (!decoder_context) {
            throw std::bad_alloc();
        }
        check_ffmpeg(
            avcodec_parameters_to_context(
                decoder_context,
                input_video_stream->codecpar),
            "copy decoder parameters");
        check_ffmpeg(
            avcodec_open2(decoder_context, decoder, nullptr),
            "open video decoder");

        std::cout
            << "Input video: " << decoder_context->width << 'x'
            << decoder_context->height << ", decoder=" << decoder->name << '\n';
    }

    void create_output() {
        check_ffmpeg(
            avformat_alloc_output_context2(
                &output_format,
                nullptr,
                nullptr,
                options.output_path.c_str()),
            "create output container");
        if (!output_format) {
            throw std::runtime_error("cannot infer output format from output path");
        }

        stream_mapping.assign(input_format->nb_streams, -1);
        create_video_encoder();
        create_passthrough_streams();

        if (!(output_format->oformat->flags & AVFMT_NOFILE)) {
            check_ffmpeg(
                avio_open(
                    &output_format->pb,
                    options.output_path.c_str(),
                    AVIO_FLAG_WRITE),
                "open output file");
            output_io_opened = true;
        }

        check_ffmpeg(
            avformat_write_header(output_format, nullptr),
            "write output header");
        header_written = true;
    }

    void create_video_encoder() {
        const AVCodec* encoder =
            avcodec_find_encoder_by_name(options.encoder_name.c_str());
        if (!encoder) {
            throw std::runtime_error(
                "FFmpeg encoder not found: " + options.encoder_name +
                ". Check that the development build includes this encoder.");
        }

        if (has_dynamic_bitrate(options.stage) &&
            options.encoder_name != "libx264") {
            std::cerr
                << "Warning: dynamic dual-encoder switching is verified only "
                << "for libx264. Encoder '" << options.encoder_name
                << "' may produce incompatible codec headers.\n";
        }
        if (has_roi_qp(options.stage) &&
            options.encoder_name != "libx264") {
            throw std::invalid_argument(
                "ROI-QP stage is currently verified only with libx264");
        }

        output_video_stream = avformat_new_stream(output_format, nullptr);
        if (!output_video_stream) {
            throw std::bad_alloc();
        }
        stream_mapping[input_video_index] = output_video_stream->index;

        encoder_context = avcodec_alloc_context3(encoder);
        if (!encoder_context) {
            throw std::bad_alloc();
        }

        AVRational frame_rate =
            av_guess_frame_rate(input_format, input_video_stream, nullptr);
        if (!valid_rational(frame_rate)) {
            frame_rate = AVRational{25, 1};
        }

        encoder_context->codec_type = AVMEDIA_TYPE_VIDEO;
        encoder_context->codec_id = encoder->id;
        encoder_context->width = decoder_context->width;
        encoder_context->height = decoder_context->height;
        encoder_context->sample_aspect_ratio =
            valid_rational(decoder_context->sample_aspect_ratio)
                ? decoder_context->sample_aspect_ratio
                : AVRational{1, 1};
        encoder_context->pix_fmt = AV_PIX_FMT_YUV420P;
        encoder_context->framerate = frame_rate;
        encoder_context->time_base = valid_rational(input_video_stream->time_base)
            ? input_video_stream->time_base
            : av_inv_q(frame_rate);
        encoder_context->gop_size =
            options.gop_size > 0
                ? options.gop_size
                : std::max(1, static_cast<int>(std::lround(av_q2d(frame_rate))));
        encoder_context->max_b_frames = 0;

        current_bitrate_bps = initial_bitrate(options);
        encoder_context->bit_rate = current_bitrate_bps;
        encoder_context->rc_max_rate = current_bitrate_bps;
        encoder_context->rc_buffer_size = static_cast<int>(
            std::min<std::int64_t>(
                current_bitrate_bps * 2,
                std::numeric_limits<int>::max()));

        encoder_context->color_range = decoder_context->color_range;
        encoder_context->color_primaries = decoder_context->color_primaries;
        encoder_context->color_trc = decoder_context->color_trc;
        encoder_context->colorspace = decoder_context->colorspace;
        encoder_context->chroma_sample_location =
            decoder_context->chroma_sample_location;

        if (output_format->oformat->flags & AVFMT_GLOBALHEADER) {
            encoder_context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }

        AVDictionary* encoder_options = nullptr;
        if (!options.preset.empty()) {
            av_dict_set(
                &encoder_options,
                "preset",
                options.preset.c_str(),
                0);
        }
        if (options.encoder_name == "libx264") {
            av_dict_set(&encoder_options, "tune", "zerolatency", 0);
            if (has_roi_qp(options.stage)) {
                av_dict_set(&encoder_options, "aq-mode", "1", 0);
            }
        }
        const int open_result =
            avcodec_open2(encoder_context, encoder, &encoder_options);
        av_dict_free(&encoder_options);
        check_ffmpeg(open_result, "open video encoder");

        if (has_dynamic_bitrate(options.stage)) {
            high_encoder_context = avcodec_alloc_context3(encoder);
            if (!high_encoder_context) {
                throw std::bad_alloc();
            }
            high_encoder_context->codec_type = encoder_context->codec_type;
            high_encoder_context->codec_id = encoder_context->codec_id;
            high_encoder_context->width = encoder_context->width;
            high_encoder_context->height = encoder_context->height;
            high_encoder_context->sample_aspect_ratio =
                encoder_context->sample_aspect_ratio;
            high_encoder_context->pix_fmt = encoder_context->pix_fmt;
            high_encoder_context->framerate = encoder_context->framerate;
            high_encoder_context->time_base = encoder_context->time_base;
            high_encoder_context->gop_size = encoder_context->gop_size;
            high_encoder_context->max_b_frames = encoder_context->max_b_frames;
            high_encoder_context->bit_rate = options.high_bitrate_bps;
            high_encoder_context->rc_max_rate = options.high_bitrate_bps;
            high_encoder_context->rc_buffer_size = static_cast<int>(
                std::min<std::int64_t>(
                    options.high_bitrate_bps * 2,
                    std::numeric_limits<int>::max()));
            high_encoder_context->color_range = encoder_context->color_range;
            high_encoder_context->color_primaries = encoder_context->color_primaries;
            high_encoder_context->color_trc = encoder_context->color_trc;
            high_encoder_context->colorspace = encoder_context->colorspace;
            high_encoder_context->chroma_sample_location =
                encoder_context->chroma_sample_location;
            high_encoder_context->flags = encoder_context->flags;

            AVDictionary* high_options = nullptr;
            if (!options.preset.empty()) {
                av_dict_set(
                    &high_options,
                    "preset",
                    options.preset.c_str(),
                    0);
            }
            if (options.encoder_name == "libx264") {
                av_dict_set(&high_options, "tune", "zerolatency", 0);
                if (has_roi_qp(options.stage)) {
                    av_dict_set(&high_options, "aq-mode", "1", 0);
                }
            }
            const int high_open_result =
                avcodec_open2(high_encoder_context, encoder, &high_options);
            av_dict_free(&high_options);
            check_ffmpeg(high_open_result, "open high-bitrate video encoder");

            if (encoder_context->extradata_size !=
                    high_encoder_context->extradata_size ||
                (encoder_context->extradata_size > 0 &&
                 std::memcmp(
                     encoder_context->extradata,
                     high_encoder_context->extradata,
                     static_cast<std::size_t>(
                         encoder_context->extradata_size)) != 0)) {
                throw std::runtime_error(
                    "low/high encoder codec headers differ; safe packet "
                    "switching is not possible with this configuration");
            }
        }

        check_ffmpeg(
            avcodec_parameters_from_context(
                output_video_stream->codecpar,
                encoder_context),
            "copy encoder parameters");
        output_video_stream->codecpar->codec_tag = 0;
        output_video_stream->time_base = encoder_context->time_base;
        output_video_stream->avg_frame_rate = frame_rate;

        std::cout
            << "Output video: encoder=" << encoder->name
            << ", fps=" << av_q2d(frame_rate)
            << ", GOP=" << encoder_context->gop_size
            << ", initial bitrate=" << current_bitrate_bps << '\n';
    }

    void create_passthrough_streams() {
        if (!options.copy_audio) {
            return;
        }

        for (unsigned int input_index = 0;
             input_index < input_format->nb_streams;
             ++input_index) {
            if (static_cast<int>(input_index) == input_video_index) {
                continue;
            }
            AVStream* input_stream = input_format->streams[input_index];
            if (input_stream->codecpar->codec_type != AVMEDIA_TYPE_AUDIO) {
                continue;
            }

            AVStream* output_stream =
                avformat_new_stream(output_format, nullptr);
            if (!output_stream) {
                throw std::bad_alloc();
            }
            check_ffmpeg(
                avcodec_parameters_copy(
                    output_stream->codecpar,
                    input_stream->codecpar),
                "copy audio stream parameters");
            output_stream->codecpar->codec_tag = 0;
            output_stream->time_base = input_stream->time_base;
            stream_mapping[input_index] = output_stream->index;
        }
    }

    void allocate_work_buffers() {
        input_packet = av_packet_alloc();
        encoded_packet = av_packet_alloc();
        if (high_encoder_context) {
            high_encoded_packet = av_packet_alloc();
        }
        decoded_frame = av_frame_alloc();
        yuv_frame = av_frame_alloc();
        if (!input_packet || !encoded_packet ||
            (high_encoder_context && !high_encoded_packet) ||
            !decoded_frame || !yuv_frame) {
            throw std::bad_alloc();
        }

        yuv_frame->format = AV_PIX_FMT_YUV420P;
        yuv_frame->width = encoder_context->width;
        yuv_frame->height = encoder_context->height;
        check_ffmpeg(
            av_frame_get_buffer(yuv_frame, 32),
            "allocate YUV420P frame");

        if (options.stage != PipelineStage::Fixed) {
            detector = create_detector(
                options.detector_name,
                options.model_path,
                options.detector_width,
                options.detector_height,
                options.score_threshold,
                options.nms_threshold,
                options.top_k);
            bgr_frame.create(
                encoder_context->height,
                encoder_context->width,
                CV_8UC3);
        }
    }

    void transcode_packets() {
        while (true) {
            const int read_result =
                av_read_frame(input_format, input_packet);
            if (read_result == AVERROR_EOF) {
                break;
            }
            check_ffmpeg(read_result, "read input packet");

            if (input_packet->stream_index == input_video_index) {
                decode_packet(input_packet);
            } else {
                remux_packet(input_packet);
            }
            av_packet_unref(input_packet);
        }

        decode_packet(nullptr);
        encode_frame(nullptr);
    }

    void decode_packet(const AVPacket* packet) {
        int result = avcodec_send_packet(decoder_context, packet);
        if (result == AVERROR(EAGAIN)) {
            receive_decoded_frames();
            result = avcodec_send_packet(decoder_context, packet);
        }
        if (packet == nullptr && result == AVERROR_EOF) {
            return;
        }
        check_ffmpeg(result, packet ? "send packet to decoder" : "flush decoder");
        receive_decoded_frames();
    }

    void receive_decoded_frames() {
        while (true) {
            const int result =
                avcodec_receive_frame(decoder_context, decoded_frame);
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
                return;
            }
            check_ffmpeg(result, "receive decoded frame");
            process_frame();
            av_frame_unref(decoded_frame);
        }
    }

    void convert_to_yuv420p() {
        check_ffmpeg(
            av_frame_make_writable(yuv_frame),
            "make YUV frame writable");

        to_yuv = sws_getCachedContext(
            to_yuv,
            decoded_frame->width,
            decoded_frame->height,
            static_cast<AVPixelFormat>(decoded_frame->format),
            encoder_context->width,
            encoder_context->height,
            AV_PIX_FMT_YUV420P,
            SWS_BILINEAR,
            nullptr,
            nullptr,
            nullptr);
        if (!to_yuv) {
            throw std::runtime_error("cannot create YUV conversion context");
        }

        const int output_rows = sws_scale(
            to_yuv,
            decoded_frame->data,
            decoded_frame->linesize,
            0,
            decoded_frame->height,
            yuv_frame->data,
            yuv_frame->linesize);
        if (output_rows != encoder_context->height) {
            throw std::runtime_error("YUV conversion returned an incomplete frame");
        }

        yuv_frame->color_range = decoded_frame->color_range;
        yuv_frame->color_primaries = decoded_frame->color_primaries;
        yuv_frame->color_trc = decoded_frame->color_trc;
        yuv_frame->colorspace = decoded_frame->colorspace;
        yuv_frame->chroma_location = decoded_frame->chroma_location;
    }

    void convert_to_bgr() {
        to_bgr = sws_getCachedContext(
            to_bgr,
            encoder_context->width,
            encoder_context->height,
            AV_PIX_FMT_YUV420P,
            bgr_frame.cols,
            bgr_frame.rows,
            AV_PIX_FMT_BGR24,
            SWS_BILINEAR,
            nullptr,
            nullptr,
            nullptr);
        if (!to_bgr) {
            throw std::runtime_error("cannot create BGR conversion context");
        }

        std::uint8_t* destination_data[4]{
            bgr_frame.data,
            nullptr,
            nullptr,
            nullptr
        };
        int destination_linesize[4]{
            static_cast<int>(bgr_frame.step),
            0,
            0,
            0
        };
        const int output_rows = sws_scale(
            to_bgr,
            yuv_frame->data,
            yuv_frame->linesize,
            0,
            encoder_context->height,
            destination_data,
            destination_linesize);
        if (output_rows != bgr_frame.rows) {
            throw std::runtime_error("BGR conversion returned an incomplete frame");
        }
    }

    std::int64_t normalized_duration() const {
        if (decoded_frame->duration > 0) {
            return std::max<std::int64_t>(
                1,
                av_rescale_q(
                    decoded_frame->duration,
                    input_video_stream->time_base,
                    encoder_context->time_base));
        }
        return std::max<std::int64_t>(
            1,
            av_rescale_q(
                1,
                av_inv_q(encoder_context->framerate),
                encoder_context->time_base));
    }

    std::int64_t normalized_pts(std::int64_t duration) {
        std::int64_t source_pts = decoded_frame->best_effort_timestamp;
        std::int64_t pts = AV_NOPTS_VALUE;
        if (source_pts != AV_NOPTS_VALUE) {
            pts = av_rescale_q(
                source_pts,
                input_video_stream->time_base,
                encoder_context->time_base);
        }

        if (pts == AV_NOPTS_VALUE) {
            pts = last_encoder_pts == AV_NOPTS_VALUE
                ? 0
                : last_encoder_pts + last_encoder_duration;
        }
        if (last_encoder_pts != AV_NOPTS_VALUE && pts <= last_encoder_pts) {
            pts = last_encoder_pts + last_encoder_duration;
        }
        last_encoder_pts = pts;
        last_encoder_duration = duration;
        return pts;
    }

    BitrateDecision make_bitrate_decision(bool target_detected) {
        if (has_dynamic_bitrate(options.stage)) {
            return bitrate_controller.update(target_detected);
        }
        if (options.stage == PipelineStage::Detect) {
            return BitrateDecision{
                BitrateState::High,
                options.high_bitrate_bps,
                false
            };
        }
        return BitrateDecision{
            BitrateState::High,
            options.fixed_bitrate_bps,
            false
        };
    }

    std::vector<RoiRegion> attach_roi_regions(
        AVFrame* frame,
        const std::vector<Detection>& detections) {
        av_frame_remove_side_data(
            frame,
            AV_FRAME_DATA_REGIONS_OF_INTEREST);
        if (!has_roi_qp(options.stage) || detections.empty()) {
            return {};
        }

        std::vector<RoiRegion> regions = build_roi_regions(
            detections,
            frame->width,
            frame->height,
            options.roi_padding,
            options.roi_qoffset,
            options.roi_alignment);
        if (regions.empty()) {
            return regions;
        }

        AVFrameSideData* side_data = av_frame_new_side_data(
            frame,
            AV_FRAME_DATA_REGIONS_OF_INTEREST,
            regions.size() * sizeof(AVRegionOfInterest));
        if (!side_data) {
            throw std::bad_alloc();
        }
        auto* encoder_regions =
            reinterpret_cast<AVRegionOfInterest*>(side_data->data);
        for (std::size_t index = 0; index < regions.size(); ++index) {
            const RoiRegion& region = regions[index];
            AVRegionOfInterest& encoder_region = encoder_regions[index];
            encoder_region.self_size = sizeof(AVRegionOfInterest);
            encoder_region.left = region.box.x;
            encoder_region.top = region.box.y;
            encoder_region.right = region.box.x + region.box.width;
            encoder_region.bottom = region.box.y + region.box.height;
            encoder_region.qoffset = AVRational{
                region.qoffset_numerator,
                region.qoffset_denominator
            };
        }
        return regions;
    }

    void apply_bitrate_decision(
        const BitrateDecision& decision,
        AVFrame* frame) {
        if (decision.target_bitrate_bps == current_bitrate_bps) {
            return;
        }

        current_bitrate_bps = decision.target_bitrate_bps;
        use_high_encoder = decision.state == BitrateState::High;

        if (decision.state_changed) {
            ++bitrate_switches;
            std::cout
                << "Bitrate switch at frame " << frame_index
                << ": state=" << to_string(decision.state)
                << ", target=" << current_bitrate_bps << '\n';
            if (options.force_keyframe_on_switch) {
                frame->pict_type = AV_PICTURE_TYPE_I;
            }
        }
    }

    void process_frame() {
        const Clock::time_point convert_begin = Clock::now();
        convert_to_yuv420p();
        const Clock::time_point convert_end = Clock::now();

        std::vector<Detection> detections;
        Clock::time_point inference_end = convert_end;
        if (detector) {
            convert_to_bgr();
            detections = detector->detect(bgr_frame);
            inference_end = Clock::now();
        }

        const bool target_detected = !detections.empty();
        const BitrateDecision decision =
            make_bitrate_decision(target_detected);

        const Clock::time_point overlay_begin = Clock::now();
        if (!detections.empty()) {
            draw_boxes_yuv420p(
                Yuv420pView{
                    yuv_frame->data[0],
                    yuv_frame->data[1],
                    yuv_frame->data[2],
                    yuv_frame->linesize[0],
                    yuv_frame->linesize[1],
                    yuv_frame->linesize[2],
                    yuv_frame->width,
                    yuv_frame->height
                },
                detections,
                options.box_thickness);
        }
        const Clock::time_point overlay_end = Clock::now();

        yuv_frame->duration = normalized_duration();
        yuv_frame->pts = normalized_pts(yuv_frame->duration);
        yuv_frame->pict_type = AV_PICTURE_TYPE_NONE;
        const std::vector<RoiRegion> roi_regions =
            attach_roi_regions(yuv_frame, detections);
        const double current_roi_area_ratio = roi_area_ratio(
            roi_regions,
            yuv_frame->width,
            yuv_frame->height);
        apply_bitrate_decision(decision, yuv_frame);

        const Clock::time_point encode_begin = Clock::now();
        encode_frame(yuv_frame);
        const Clock::time_point encode_end = Clock::now();

        if (target_detected) {
            ++frames_with_detection;
        }
        if (decision.state == BitrateState::High) {
            ++high_bitrate_frames;
        }
        if (!roi_regions.empty()) {
            ++frames_with_roi;
            roi_area_ratio_sum += current_roi_area_ratio;
        }

        const double pts_seconds =
            yuv_frame->pts * av_q2d(encoder_context->time_base);
        if (!have_timeline) {
            first_pts_seconds = pts_seconds;
            have_timeline = true;
        }
        last_pts_seconds = pts_seconds;

        metrics.write(FrameMetrics{
            frame_index,
            yuv_frame->pts,
            pts_seconds,
            static_cast<int>(detections.size()),
            maximum_score(detections),
            decision.state,
            decision.target_bitrate_bps,
            decision.state_changed,
            elapsed_ms(convert_begin, convert_end),
            elapsed_ms(convert_end, inference_end),
            elapsed_ms(overlay_begin, overlay_end),
            elapsed_ms(encode_begin, encode_end),
            static_cast<int>(roi_regions.size()),
            current_roi_area_ratio,
            roi_regions.empty() ? 0.0F : options.roi_qoffset,
            detections
        });
        ++frame_index;
    }

    void encode_frame(AVFrame* frame) {
        if (high_encoder_context) {
            encode_frame_with_context(
                encoder_context,
                encoded_packet,
                frame,
                !use_high_encoder);
            encode_frame_with_context(
                high_encoder_context,
                high_encoded_packet,
                frame,
                use_high_encoder);
            return;
        }
        encode_frame_with_context(
            encoder_context,
            encoded_packet,
            frame,
            true);
    }

    void encode_frame_with_context(
        AVCodecContext* context,
        AVPacket* packet,
        AVFrame* frame,
        bool write_packets) {
        int result = avcodec_send_frame(context, frame);
        if (result == AVERROR(EAGAIN)) {
            drain_encoded_packets(context, packet, write_packets);
            result = avcodec_send_frame(context, frame);
        }
        if (frame == nullptr && result == AVERROR_EOF) {
            return;
        }
        check_ffmpeg(result, frame ? "send frame to encoder" : "flush encoder");
        drain_encoded_packets(context, packet, write_packets);
    }

    void drain_encoded_packets(
        AVCodecContext* context,
        AVPacket* packet,
        bool write_packets) {
        while (true) {
            const int result =
                avcodec_receive_packet(context, packet);
            if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) {
                return;
            }
            check_ffmpeg(result, "receive encoded packet");

            if (write_packets) {
                video_bytes += packet->size;
                av_packet_rescale_ts(
                    packet,
                    context->time_base,
                    output_video_stream->time_base);
                packet->stream_index = output_video_stream->index;
                check_ffmpeg(
                    av_interleaved_write_frame(output_format, packet),
                    "write encoded packet");
            }
            av_packet_unref(packet);
        }
    }

    void remux_packet(AVPacket* packet) {
        const int input_index = packet->stream_index;
        if (input_index < 0 ||
            input_index >= static_cast<int>(stream_mapping.size())) {
            return;
        }
        const int output_index = stream_mapping[input_index];
        if (output_index < 0) {
            return;
        }

        AVStream* input_stream = input_format->streams[input_index];
        AVStream* output_stream = output_format->streams[output_index];
        av_packet_rescale_ts(
            packet,
            input_stream->time_base,
            output_stream->time_base);
        packet->stream_index = output_index;
        packet->pos = -1;
        check_ffmpeg(
            av_interleaved_write_frame(output_format, packet),
            "remux audio packet");
    }

    void finish_output() {
        check_ffmpeg(av_write_trailer(output_format), "write output trailer");
        trailer_written = true;
        metrics.flush();
    }

    void print_summary() const {
        double duration_seconds = 0.0;
        if (have_timeline) {
            duration_seconds =
                std::max(0.0, last_pts_seconds - first_pts_seconds) +
                last_encoder_duration *
                    av_q2d(encoder_context->time_base);
        }
        const double average_bitrate =
            duration_seconds > 0.0
                ? static_cast<double>(video_bytes) * 8.0 / duration_seconds
                : 0.0;

        std::cout
            << "\nCompleted\n"
            << "  Frames: " << frame_index << '\n'
            << "  Frames with detections: " << frames_with_detection << '\n'
            << "  Encoded video bytes: " << video_bytes << '\n'
            << "  Approx. average video bitrate: "
            << static_cast<std::int64_t>(std::llround(average_bitrate))
            << " bps\n"
            << "  Metrics: " << options.metrics_path << '\n';
        if (has_dynamic_bitrate(options.stage)) {
            std::cout
                << "  High-bitrate frames: " << high_bitrate_frames << '\n'
                << "  Bitrate switches: " << bitrate_switches << '\n';
        }
        if (has_roi_qp(options.stage)) {
            const double average_roi_area =
                frames_with_roi > 0
                    ? roi_area_ratio_sum / frames_with_roi
                    : 0.0;
            std::cout
                << "  Frames with ROI-QP: " << frames_with_roi << '\n'
                << "  Average ROI area ratio: "
                << average_roi_area << '\n'
                << "  ROI qoffset: " << options.roi_qoffset << '\n';
        }
    }

    PipelineOptions options;
    BitrateController bitrate_controller;
    MetricsLogger metrics;
    std::unique_ptr<IDetector> detector;

    AVFormatContext* input_format{};
    AVFormatContext* output_format{};
    AVCodecContext* decoder_context{};
    AVCodecContext* encoder_context{};
    AVCodecContext* high_encoder_context{};
    AVStream* input_video_stream{};
    AVStream* output_video_stream{};
    AVPacket* input_packet{};
    AVPacket* encoded_packet{};
    AVPacket* high_encoded_packet{};
    AVFrame* decoded_frame{};
    AVFrame* yuv_frame{};
    SwsContext* to_yuv{};
    SwsContext* to_bgr{};

    int input_video_index{-1};
    std::vector<int> stream_mapping;
    cv::Mat bgr_frame;

    bool output_io_opened{};
    bool header_written{};
    bool trailer_written{};
    bool use_high_encoder{};
    std::int64_t current_bitrate_bps{};
    std::int64_t last_encoder_pts{AV_NOPTS_VALUE};
    std::int64_t last_encoder_duration{1};
    std::int64_t frame_index{};
    std::int64_t frames_with_detection{};
    std::int64_t high_bitrate_frames{};
    std::int64_t bitrate_switches{};
    std::int64_t frames_with_roi{};
    std::int64_t video_bytes{};
    double roi_area_ratio_sum{};
    bool have_timeline{};
    double first_pts_seconds{};
    double last_pts_seconds{};
};

VideoPipeline::VideoPipeline(PipelineOptions options)
    : impl_(std::make_unique<Impl>(std::move(options))) {
}

VideoPipeline::~VideoPipeline() = default;

int VideoPipeline::run() {
    impl_->open_input();
    impl_->create_output();
    impl_->allocate_work_buffers();
    impl_->transcode_packets();
    impl_->finish_output();
    impl_->print_summary();
    return 0;
}

} // namespace smartcoder
