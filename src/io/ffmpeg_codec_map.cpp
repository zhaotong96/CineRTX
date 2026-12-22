// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "ffmpeg_io_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/pixdesc.h>
}

#include "bitstream.h"

namespace rtx {
namespace ffmpeg_detail {

// Phase 13 (Wave 1-A): Deterministic MP4 audio/subtitle compatibility matrix (wired into Demuxer/Muxer).
[[nodiscard]] bool isMp4DirectCopyAudioCodec(AVCodecID id) noexcept {
    return id == AV_CODEC_ID_AAC || id == AV_CODEC_ID_MP3 || id == AV_CODEC_ID_OPUS ||
           id == AV_CODEC_ID_ALAC || id == AV_CODEC_ID_AC3 || id == AV_CODEC_ID_EAC3;
}

[[nodiscard]] bool isMp4TextSubtitleCodec(AVCodecID id) noexcept {
    return id == AV_CODEC_ID_MOV_TEXT || id == AV_CODEC_ID_SUBRIP || id == AV_CODEC_ID_ASS ||
           id == AV_CODEC_ID_SSA || id == AV_CODEC_ID_WEBVTT;
}

std::string avErrorString(int error) {
    char buffer[AV_ERROR_MAX_STRING_SIZE] = {};
    if (av_strerror(error, buffer, sizeof(buffer)) < 0) {
        return "FFmpeg error " + std::to_string(error);
    }
    return buffer;
}
std::string pathExtension(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(c | 0x20); });
    return ext;
}
VideoCodec codecFromAv(AVCodecID id) {
    switch (id) {
        case AV_CODEC_ID_H264:
            return VideoCodec::H264;
        case AV_CODEC_ID_HEVC:
            return VideoCodec::HEVC;
        case AV_CODEC_ID_AV1:
            return VideoCodec::AV1;
        case AV_CODEC_ID_PRORES:
            return VideoCodec::ProRes;
        case AV_CODEC_ID_DNXHD:
            return VideoCodec::Dnxhd;
        default:
            return VideoCodec::Unknown;
    }
}
AVCodecID codecToAv(VideoCodec codec) {
    switch (codec) {
        case VideoCodec::H264:
            return AV_CODEC_ID_H264;
        case VideoCodec::HEVC:
            return AV_CODEC_ID_HEVC;
        case VideoCodec::AV1:
            return AV_CODEC_ID_AV1;
        default:
            return AV_CODEC_ID_NONE;
    }
}
ColorDescription colorFromAv(const AVCodecParameters& parameters) {
    const ColorPrimaries pri = parameters.color_primaries == AVCOL_PRI_BT2020
                                   ? ColorPrimaries::BT2020 : ColorPrimaries::BT709;
    const TransferFunction trc = parameters.color_trc == AVCOL_TRC_SMPTE2084
                                     ? TransferFunction::SMPTE2084
                                     : (parameters.color_trc == AVCOL_TRC_ARIB_STD_B67
                                            ? TransferFunction::HLG : TransferFunction::BT709);
    const MatrixCoefficients mat = parameters.color_space == AVCOL_SPC_BT2020_NCL
                                       ? MatrixCoefficients::BT2020NC : MatrixCoefficients::BT709;
    const ColorRange rng = parameters.color_range == AVCOL_RANGE_JPEG
                               ? ColorRange::Full : ColorRange::Limited;
    return {pri, trc, mat, rng};
}
void colorToAv(const ColorDescription& color, AVCodecParameters& parameters) {
    const auto [pri, trc, mat, rng] = color;
    parameters.color_primaries = pri == ColorPrimaries::BT2020 ? AVCOL_PRI_BT2020 : AVCOL_PRI_BT709;
    parameters.color_trc = trc == TransferFunction::SMPTE2084
                               ? AVCOL_TRC_SMPTE2084
                               : (trc == TransferFunction::HLG ? AVCOL_TRC_ARIB_STD_B67 : AVCOL_TRC_BT709);
    parameters.color_space = mat == MatrixCoefficients::BT2020NC ? AVCOL_SPC_BT2020_NCL : AVCOL_SPC_BT709;
    parameters.color_range = rng == ColorRange::Full ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
}
Hdr10Metadata hdrFromSideData(const AVCodecParameters& parameters) {
    Hdr10Metadata hdr;
    for (int i = 0; i < parameters.nb_coded_side_data; ++i) {
        const AVPacketSideData& side = parameters.coded_side_data[i];
        if (side.type == AV_PKT_DATA_MASTERING_DISPLAY_METADATA &&
            side.size >= sizeof(AVMasteringDisplayMetadata)) {
            AVMasteringDisplayMetadata mastering{};
            std::memcpy(&mastering, side.data, sizeof(mastering));
            if (mastering.has_primaries) {
                auto scale = [](AVRational value) {
                    return static_cast<uint16_t>(
                        std::min<int64_t>(65535, std::llround(value.num * 50000.0 / value.den)));
                };
                auto& [rx, ry, gx, gy, bx, by, wx, wy, max_l, min_l] = hdr.mastering;
                (void)max_l; (void)min_l;
                rx = scale(mastering.display_primaries[0][0]);
                ry = scale(mastering.display_primaries[0][1]);
                gx = scale(mastering.display_primaries[1][0]);
                gy = scale(mastering.display_primaries[1][1]);
                bx = scale(mastering.display_primaries[2][0]);
                by = scale(mastering.display_primaries[2][1]);
                wx = scale(mastering.white_point[0]);
                wy = scale(mastering.white_point[1]);
                hdr.enabled = true;
            }
            if (mastering.has_luminance) {
                auto& [rx, ry, gx, gy, bx, by, wx, wy, max_l, min_l] = hdr.mastering;
                (void)rx; (void)ry; (void)gx; (void)gy; (void)bx; (void)by; (void)wx; (void)wy;
                max_l = static_cast<uint32_t>(
                    std::llround(mastering.max_luminance.num * 10000.0 /
                                 mastering.max_luminance.den));
                min_l = static_cast<uint32_t>(
                    std::llround(mastering.min_luminance.num * 10000.0 /
                                 mastering.min_luminance.den));
                hdr.enabled = true;
            }
        } else if (side.type == AV_PKT_DATA_CONTENT_LIGHT_LEVEL &&
                   side.size >= sizeof(AVContentLightMetadata)) {
            AVContentLightMetadata light{};
            std::memcpy(&light, side.data, sizeof(light));
            const auto toContentLightLevel = [](std::uint32_t value) {
                return static_cast<std::uint16_t>(std::min<std::uint32_t>(
                    value, std::numeric_limits<std::uint16_t>::max()));
            };
            hdr.cll.first = toContentLightLevel(light.MaxCLL);
            hdr.cll.second = toContentLightLevel(light.MaxFALL);
            hdr.enabled = true;
        }
    }
    if (!hdr.enabled && parameters.color_trc == AVCOL_TRC_SMPTE2084) {
        hdr.enabled = true;
    }
    return hdr;
}
void mergeHevcBitstreamMetadata(
    const AVCodecParameters& parameters,
    const std::tuple<bool, bool, int, int, int, bool>& vui,
    const std::tuple<bool, bool, std::array<uint16_t, 8>, uint32_t, uint32_t, uint16_t, uint16_t>& sei,
    MediaInfo& info) {
    const auto& [vui_has_col, vui_has_vst, vui_pri, vui_trc, vui_mat, vui_full] = vui;
    const auto& [sei_has_md, sei_has_cll, sei_prim, sei_max_l, sei_min_l, sei_max_cll, sei_max_fall] = sei;
    const bool container_primaries = parameters.color_primaries != AVCOL_PRI_UNSPECIFIED;
    const bool container_transfer = parameters.color_trc != AVCOL_TRC_UNSPECIFIED;
    const bool container_matrix = parameters.color_space != AVCOL_SPC_UNSPECIFIED;
    const bool vui_primaries = vui_has_col && vui_pri != 2;
    const bool vui_transfer = vui_has_col && vui_trc != 2;
    const bool vui_matrix = vui_has_col && vui_mat != 2;

    if (!container_primaries && vui_primaries) {
        auto& [c_pri, c_trc, c_mat, c_rng] = info.color;
        if (vui_pri == 9) c_pri = ColorPrimaries::BT2020;
        else if (vui_pri == 1) c_pri = ColorPrimaries::BT709;
        if (vui_trc == 16) c_trc = TransferFunction::SMPTE2084;
        else if (vui_trc == 18) c_trc = TransferFunction::HLG;
        else if (vui_trc == 1) c_trc = TransferFunction::BT709;
        if (vui_mat == 9) c_mat = MatrixCoefficients::BT2020NC;
        else if (vui_mat == 1) c_mat = MatrixCoefficients::BT709;
        c_rng = vui_full ? ColorRange::Full : ColorRange::Limited;
    }
    const bool has_primaries = container_primaries || vui_primaries;
    const bool has_transfer = container_transfer || vui_transfer;
    const bool has_matrix = container_matrix || vui_matrix;

    if (sei_has_md || sei_has_cll) {
        info.hdr.enabled = true;
        auto& [m_rx, m_ry, m_gx, m_gy, m_bx, m_by, m_wx, m_wy, m_max, m_min] = info.hdr.mastering;
        if (sei_has_md && (m_rx == 0 || m_max == 0)) {
            m_rx = sei_prim[0]; m_ry = sei_prim[1];
            m_gx = sei_prim[2]; m_gy = sei_prim[3];
            m_bx = sei_prim[4]; m_by = sei_prim[5];
            m_wx = sei_prim[6]; m_wy = sei_prim[7];
            m_max = sei_max_l; m_min = sei_min_l;
        }
        if (sei_has_cll && info.hdr.cll.first == 0 && info.hdr.cll.second == 0) {
            info.hdr.cll.first = sei_max_cll;
            info.hdr.cll.second = sei_max_fall;
        }
    }
    if (info.hdr.enabled) {
        auto& [c_pri, c_trc, c_mat, c_rng] = info.color;
        (void)c_rng;
        if (!has_primaries) {
            c_pri = ColorPrimaries::BT2020;
        }
        if (!has_transfer) {
            c_trc = TransferFunction::SMPTE2084;
        }
        if (!has_matrix) {
            c_mat = MatrixCoefficients::BT2020NC;
        }
        info.hdr.color = info.color;
        // HDR10 signals that omit colour metadata still require the PQ
        // container description; fill only the gaps so an explicit HLG or
        // BT.2020 declaration survives untouched.
    }
    info.hdr_source = info.hdr.enabled;
}
int detectBitDepth(const AVCodecParameters& parameters, VideoCodec codec) {
    int bits = parameters.bits_per_raw_sample;
    if (bits <= 0 && parameters.format >= 0) {
        const AVPixFmtDescriptor* descriptor =
            av_pix_fmt_desc_get(static_cast<AVPixelFormat>(parameters.format));
        if (descriptor != nullptr && descriptor->comp[0].depth > 0) {
            bits = descriptor->comp[0].depth;
        }
    }
    if (bits <= 0 && parameters.extradata != nullptr && parameters.extradata_size > 0) {
        if (codec == VideoCodec::HEVC) {
            bits = hevcConfigBitDepth(parameters.extradata,
                                      static_cast<size_t>(parameters.extradata_size));
        } else if (codec == VideoCodec::H264) {
            bits = avcConfigBitDepth(parameters.extradata,
                                     static_cast<size_t>(parameters.extradata_size));
        }
    }
    return bits > 0 ? bits : 8;
}

}  // namespace ffmpeg_detail
}  // namespace rtx
