// On-screen performance overlay: a few text lines rasterized on the CPU with a tiny 5x7 font
// into a small image, copied into the swapchain image (top-left) at present time.
#include "overlay.h"
#include "vk.h"
#include "../log.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace
{
// 5x7 glyphs, one string of 7 rows of 5 chars ('#' = on) per character.
struct Glyph { char c; const char* rows; };
const Glyph kFont[] = {
    { '0', " ### #   ##  ### # ###  ##   # ### " }, { '1', "  #   ##    #    #    #    #   ### " },
    { '2', " ### #   #    #   #   #   #   #####" }, { '3', "#####   #   #     #     ##   # ### " },
    { '4', "   #   ##  # # #  # #####   #    # " }, { '5', "######    ####     #    ##   # ### " },
    { '6', "  ##  #   #    #### #   ##   # ### " }, { '7', "#####    #   #   #   #    #    #   " },
    { '8', " ### #   ##   # ### #   ##   # ### " }, { '9', " ### #   ##   # ####    #   #  ##  " },
    { 'A', " ### #   ##   #######   ##   ##   #" }, { 'B', "#### #   ##   ##### #   ##   ##### " },
    { 'C', " ### #   ##    #    #    #   # ### " }, { 'D', "#### #   ##   ##   ##   ##   ##### " },
    { 'E', "######    #    #### #    #    #####" }, { 'F', "######    #    #### #    #    #    " },
    { 'G', " ### #   ##    # ####   ##   # ####" }, { 'H', "#   ##   ##   #######   ##   ##   #" },
    { 'I', " ###   #    #    #    #    #   ### " }, { 'J', "  ###   #    #    #    # #  #  ##  " },
    { 'K', "#   ##  # # #  ##   # #  #  # #   #" }, { 'L', "#    #    #    #    #    #    #####" },
    { 'M', "#   ### ### # ##   ##   ##   ##   #" }, { 'N', "#   ###  ## # ##  ###   ##   ##   #" },
    { 'O', " ### #   ##   ##   ##   ##   # ### " }, { 'P', "#### #   ##   ##### #    #    #    " },
    { 'Q', " ### #   ##   ##   ## # ##  #  ## #" }, { 'R', "#### #   ##   ##### # #  #  # #   #" },
    { 'S', " #####    #     ###     #    ##### " }, { 'T', "#####  #    #    #    #    #    #  " },
    { 'U', "#   ##   ##   ##   ##   ##   # ### " }, { 'V', "#   ##   ##   ##   ##   # # #   #  " },
    { 'W', "#   ##   ##   ## # ## # ## # # # # " }, { 'X', "#   ##   # # #   #   # # #   ##   #" },
    { 'Y', "#   ##   # # #   #    #    #    #  " }, { 'Z', "#####    #   #   #   #   #    #####" },
    { '.', "                              ##   " }, { ':', "      ##             ##            " },
    { '%', "##   ##  #   #   #   #   #  ##   ##" }, { '/', "    #    #   #   #   #    #    #   " },
    { '(', "  #   #   #    #    #     #     #  " }, { ')', " #     #     #    #    #   #   #   " },
    { '-', "               ###                 " }, { '+', "       #    #  #####  #    #       " },
    { 'x', "          #   # # #   #   # # #   #" }, { ' ', "                                   " },
};

const char* GlyphRows(char c)
{
    if (c >= 'a' && c <= 'z' && c != 'x') c = char(c - 32);
    for (auto& g : kFont) if (g.c == c) return g.rows;
    return kFont[std::size(kFont) - 1].rows;
}

constexpr uint32_t kCharW = 6, kCharH = 9, kMaxCols = 48, kMaxRows = 6;
constexpr uint32_t kImgW = kMaxCols * kCharW + 4, kImgH = kMaxRows * kCharH + 4;

VkImageObj s_img;
VkBufferObj s_buf;
uint32_t s_w = 0, s_h = 0;   // used part
std::vector<std::string> s_lines;
bool s_dirty = false;

// Android: the counter and the OPCIONES button are drawn by the app's own views (com.bo3recomp.Hud: smooth
// text, translucent panels) instead of these bitmaps. The view polls the text and reports the button's
// rectangle; once it has, nothing is drawn here (the rectangle still serves the hit test).
std::atomic<bool> s_hudActive{ false };
std::atomic<bool> s_ready{ false };
std::mutex s_textLock;
std::string s_text;   // the lines, '\n' separated (for the view)
std::atomic<float> s_btnRect[4] = { 0.9f, 0.0f, 1.0f, 0.1f };
// Android's gear button can be moved (hold, then drag): the centre the user chose, as a fraction of the screen (negative = the default corner)
std::atomic<float> s_userCx{ -1 }, s_userCy{ -1 };
std::atomic<bool> s_btnDragging{ false };
}

#ifdef __ANDROID__
#include <jni.h>
extern "C" JNIEXPORT jstring JNICALL Java_com_bo3recomp_Hud_nativeLines(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> g(s_textLock);
    return env->NewStringUTF(s_text.c_str());
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_bo3recomp_Hud_nativeReady(JNIEnv*, jclass) { return s_ready.load(); }
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_bo3recomp_Hud_nativeButtonPos(JNIEnv* env, jclass)
{
    float r[4];
    OverlayButtonRect(r);   // (padded, symmetric around the centre)
    float v[3] = { (r[0] + r[2]) / 2, (r[1] + r[3]) / 2, s_btnDragging.load() ? 1.0f : 0.0f };
    jfloatArray a = env->NewFloatArray(3);
    env->SetFloatArrayRegion(a, 0, 3, v);
    return a;
}
extern "C" JNIEXPORT void JNICALL Java_com_bo3recomp_Hud_nativeSetButtonPos(JNIEnv*, jclass, jfloat cx, jfloat cy)
{
    s_userCx = cx; s_userCy = cy;
}
extern "C" JNIEXPORT void JNICALL Java_com_bo3recomp_Hud_nativeButtonRect(JNIEnv*, jclass, jfloat x0, jfloat y0, jfloat x1, jfloat y1)
{
    s_btnRect[0] = x0; s_btnRect[1] = y0; s_btnRect[2] = x1; s_btnRect[3] = y1;
    s_hudActive = true;
}
#endif

void OverlayMarkReady() { s_ready = true; }

void OverlaySetText(const std::vector<std::string>& lines)
{
    {
        std::string t;
        for (size_t i = 0; i < lines.size(); i++) t += (i ? "\n" : "") + lines[i];
        std::lock_guard<std::mutex> g(s_textLock);
        s_text = t;
    }
    s_lines = lines;
    if (s_lines.size() > kMaxRows) s_lines.resize(kMaxRows);
    s_dirty = true;
}

void OverlayRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent)
{
    if (s_lines.empty() || s_hudActive) return;
    if (!s_img.image)
    {
        s_img = VkCreateImage(kImgW, kImgH, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        s_buf = VkCreateBuffer(uint64_t(kImgW) * kImgH * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    }
    if (s_dirty)
    {
        // (the previous present that used the buffer finished: the caller waited for its fence)
        s_dirty = false;
        size_t cols = 0;
        for (auto& l : s_lines) cols = std::max(cols, std::min<size_t>(l.size(), kMaxCols));
        s_w = uint32_t(cols) * kCharW + 4;
        s_h = uint32_t(s_lines.size()) * kCharH + 3;
        uint32_t* px = static_cast<uint32_t*>(s_buf.mapped);
        for (uint32_t i = 0; i < kImgW * kImgH; i++) px[i] = 0xFF101010;   // dark background (BGRA)
        for (size_t row = 0; row < s_lines.size(); row++)
        {
            uint32_t color = row == 0 ? 0xFF40FF40 : 0xFFE0E0E0;   // first line green
            const std::string& l = s_lines[row];
            for (size_t col = 0; col < l.size() && col < kMaxCols; col++)
            {
                const char* g = GlyphRows(l[col]);
                for (uint32_t y = 0; y < 7; y++)
                    for (uint32_t x = 0; x < 5; x++)
                        if (g[y * 5 + x] == '#') px[(2 + row * kCharH + y) * kImgW + 2 + col * kCharW + x] = color;
            }
        }
        VkTransition(cmd, s_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy bic{};
        bic.bufferRowLength = kImgW;
        bic.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        bic.imageExtent = { kImgW, kImgH, 1 };
        vkCmdCopyBufferToImage(cmd, s_buf.buffer, s_img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    }
    VkTransition(cmd, s_img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    // scale 2x on screens of 1080p and up
    int sc = extent.height >= 1000 ? 3 : 2;
    VkImageBlit b{};
    b.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    b.srcOffsets[1] = { int(s_w), int(s_h), 1 };
    b.dstSubresource = b.srcSubresource;
    b.dstOffsets[0] = { 8, 8, 0 };
    b.dstOffsets[1] = { std::min(8 + int(s_w) * sc, int(extent.width)), std::min(8 + int(s_h) * sc, int(extent.height)), 1 };
    vkCmdBlitImage(cmd, s_img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
}

// ---------------------------------------------------------------- options button
namespace
{
constexpr const char* kButtonText = "OPCIONES";
constexpr uint32_t kBtnW = 8 * kCharW + 9, kBtnH = kCharH + 8;
VkImageObj s_btn;
VkBufferObj s_btnBuf;
}

void OverlayButtonRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent)
{
    if (s_hudActive) return;
    if (!s_btn.image)
    {
        s_btn = VkCreateImage(kBtnW, kBtnH, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        s_btnBuf = VkCreateBuffer(uint64_t(kBtnW) * kBtnH * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        uint32_t* px = static_cast<uint32_t*>(s_btnBuf.mapped);
        for (uint32_t y = 0; y < kBtnH; y++)
            for (uint32_t x = 0; x < kBtnW; x++)
            {
                bool border = x == 0 || y == 0 || x == kBtnW - 1 || y == kBtnH - 1;
                px[y * kBtnW + x] = border ? 0xFFC0C0C0 : 0xFF202020;
            }
        for (size_t col = 0; kButtonText[col]; col++)
        {
            const char* g = GlyphRows(kButtonText[col]);
            for (uint32_t y = 0; y < 7; y++)
                for (uint32_t x = 0; x < 5; x++)
                    if (g[y * 5 + x] == '#') px[(5 + y) * kBtnW + 5 + col * kCharW + x] = 0xFFFFFFFF;
        }
        VkTransition(cmd, s_btn, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy bic{};
        bic.bufferRowLength = kBtnW;
        bic.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        bic.imageExtent = { kBtnW, kBtnH, 1 };
        vkCmdCopyBufferToImage(cmd, s_btnBuf.buffer, s_btn.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    }
    VkTransition(cmd, s_btn, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    // about 1/16 of the screen height, finger-sized on a phone
    int sc = std::max(2, int(extent.height / (kBtnH * 16)));
    int w = int(kBtnW) * sc, h = int(kBtnH) * sc, margin = std::max(8, int(extent.height / 60));
    int x0 = std::max(0, int(extent.width) - w - margin), y0 = margin;
    VkImageBlit b{};
    b.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    b.srcOffsets[1] = { int(kBtnW), int(kBtnH), 1 };
    b.dstSubresource = b.srcSubresource;
    b.dstOffsets[0] = { x0, y0, 0 };
    b.dstOffsets[1] = { std::min(x0 + w, int(extent.width)), std::min(y0 + h, int(extent.height)), 1 };
    vkCmdBlitImage(cmd, s_btn.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
    // hit area a bit larger than the drawing
    float W = float(extent.width), H = float(extent.height), pad = float(margin);
    s_btnRect[0] = std::max(0.0f, (x0 - pad) / W); s_btnRect[1] = 0.0f;
    s_btnRect[2] = 1.0f; s_btnRect[3] = std::min(1.0f, (y0 + h + pad) / H);
}

void OverlayButtonRect(float r[4])
{
    for (int i = 0; i < 4; i++) r[i] = s_btnRect[i].load();
    if (!s_hudActive) return;
    // the view reports the drawn button; the hit area is a bit larger, around the centre (the user's, once moved)
    float w = r[2] - r[0], h = r[3] - r[1];
    float cx = s_userCx.load(), cy = s_userCy.load();
    if (cx < 0 || cy < 0) { cx = (r[0] + r[2]) / 2; cy = (r[1] + r[3]) / 2; }
    float hw = w * 0.75f, hh = h * 0.75f;
    cx = std::min(std::max(cx, w / 2), 1 - w / 2); cy = std::min(std::max(cy, h / 2), 1 - h / 2);
    r[0] = cx - hw; r[2] = cx + hw; r[1] = cy - hh; r[3] = cy + hh;
}

void OverlayButtonDrag(float x, float y)
{
    if (x >= 0 && y >= 0) { s_userCx = x; s_userCy = y; }   // (negative: only the "being moved" mark)
    s_btnDragging = true;
}

void OverlayButtonDragEnd() { s_btnDragging = false; }

// ---------------------------------------------------------------- shader loading indicator
// A small ring of orange dots turning in the bottom left corner while shaders / pipelines are being built: no box, no text, the picture shows
// between the dots (a bar with a label was in the way). The dots are blits of the pixels of a 10x1 image (a tail of fading oranges).
namespace
{
float s_progFrac = -1;
VkImageObj s_barImg;
VkBufferObj s_barBuf;
bool s_barInit = false;
constexpr int kDots = 10;
}

void OverlayProgressSet(float fraction, const char*)
{
    s_progFrac = fraction < 0 ? -1 : std::min(fraction, 1.0f);
}

void OverlayProgressRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent)
{
    if (s_progFrac < 0 || !extent.width || !extent.height) return;
    if (!s_barImg.image)
    {
        s_barImg = VkCreateImage(kDots, 1, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        s_barBuf = VkCreateBuffer(kDots * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
    }
    if (!s_barInit)
    {
        s_barInit = true;
        uint32_t* bp = static_cast<uint32_t*>(s_barBuf.mapped);
        for (int i = 0; i < kDots; i++)   // 0 = the head (bright orange), the tail fades into a dark ember
        {
            float f = float(i) / (kDots - 1);
            uint32_t r = uint32_t(255 * (1 - f) + 70 * f), g = uint32_t(138 * (1 - f) + 30 * f), b = uint32_t(30 * (1 - f) + 12 * f);
            bp[i] = 0xFF000000u | r << 16 | g << 8 | b;   // (BGRA)
        }
        VkTransition(cmd, s_barImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy bic{};
        bic.bufferRowLength = kDots;
        bic.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        bic.imageExtent = { kDots, 1, 1 };
        vkCmdCopyBufferToImage(cmd, s_barBuf.buffer, s_barImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    }
    VkTransition(cmd, s_barImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const int W = int(extent.width), H = int(extent.height);
    const int dot = std::max(6, H / 90), radius = std::max(12, H / 34), margin = std::max(14, H / 40);
    const float cx = float(margin + radius + dot), cy = float(H - margin - radius - dot);
    static const auto t0 = std::chrono::steady_clock::now();
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const int head = int(t * 9.0) % kDots;   // one turn in about a second
    // a filled rectangle of one source pixel of the dot image (scaled): the only drawing primitive here (blits do not blend)
    auto fill = [&](int srcPix, int x0, int y0, int x1, int y1) {
        x0 = std::clamp(x0, 0, W); x1 = std::clamp(x1, 0, W); y0 = std::clamp(y0, 0, H); y1 = std::clamp(y1, 0, H);
        if (x1 <= x0 || y1 <= y0) return;
        VkImageBlit b{};
        b.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        b.srcOffsets[0] = { srcPix, 0, 0 };
        b.srcOffsets[1] = { srcPix + 1, 1, 1 };
        b.dstSubresource = b.srcSubresource;
        b.dstOffsets[0] = { x0, y0, 0 };
        b.dstOffsets[1] = { x1, y1, 1 };
        vkCmdBlitImage(cmd, s_barImg.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
    };
    // round dots: a disc as horizontal slices
    const float dr = dot * 0.5f;
    for (int i = 0; i < kDots; i++)
    {
        float a = float(((head - i + kDots) % kDots) * 2.0 * 3.14159265358979 / kDots) - 1.5707963f;   // dot i trails the head
        const float px = cx + std::cos(a) * radius, py = cy + std::sin(a) * radius;
        for (int row = 0; row < dot; row++)
        {
            const float dy = (row + 0.5f) - dr;
            const float hw = std::sqrt(std::max(0.0f, dr * dr - dy * dy));
            fill(i, int(std::lround(px - hw)), int(std::lround(py - dr)) + row, int(std::lround(px + hw)), int(std::lround(py - dr)) + row + 1);
        }
    }
    // the percentage right of the ring, drawn pixel by pixel in the head's orange with a dark shadow
    char txt[8];
    snprintf(txt, sizeof(txt), "%d%%", int(s_progFrac * 100.0f + 0.5f));
    const int ps = std::max(2, H / 200), cw = int(kCharW) * ps;
    const int tx = int(cx) + radius + dot + ps * 4, ty = int(cy) - (7 * ps) / 2;
    for (int pass = 0; pass < 2; pass++)   // 0: shadow, 1: text
        for (size_t col = 0; txt[col]; col++)
        {
            const char* g = GlyphRows(txt[col]);
            for (int y = 0; y < 7; y++)
                for (int x = 0; x < 5; x++)
                    if (g[y * 5 + x] == '#')
                    {
                        const int off = pass == 0 ? ps : 0;
                        const int x0 = tx + int(col) * cw + x * ps + off, y0 = ty + y * ps + off;
                        fill(pass == 0 ? kDots - 1 : 0, x0, y0, x0 + ps, y0 + ps);
                    }
        }
}

bool OverlayProgressVisible() { return s_progFrac >= 0; }

// ---------------------------------------------------------------- banner (shader preload before a match)
// One line of text at the bottom centre on a dark plate, e.g. "PRECARGA DE SHADERS 42%" while the shaders of the chosen map are built.
namespace
{
constexpr uint32_t kBanCols = 44, kBanW = kBanCols * kCharW + 12, kBanH = kCharH + 10;
std::mutex s_banLock;
std::string s_banText;
bool s_banDirty = false;
VkImageObj s_banImg;
VkBufferObj s_banBuf;
}

void OverlayBannerSet(const char* text)
{
    std::lock_guard<std::mutex> g(s_banLock);
    std::string t = text ? text : "";
    if (t == s_banText) return;
    s_banText = t;
    s_banDirty = true;
}

void OverlayBannerRecord(VkCommandBuffer cmd, VkImage target, VkExtent2D extent)
{
    std::string text;
    bool dirty;
    {
        std::lock_guard<std::mutex> g(s_banLock);
        text = s_banText;
        dirty = s_banDirty;
        s_banDirty = false;
    }
    if (text.empty() || !extent.width || !extent.height) return;
    if (!s_banImg.image)
    {
        s_banImg = VkCreateImage(kBanW, kBanH, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        s_banBuf = VkCreateBuffer(uint64_t(kBanW) * kBanH * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        dirty = true;
    }
    uint32_t cols = uint32_t(std::min<size_t>(text.size(), kBanCols));
    if (dirty)
    {
        uint32_t* px = static_cast<uint32_t*>(s_banBuf.mapped);
        for (uint32_t i = 0; i < kBanW * kBanH; i++) px[i] = 0xE0101010;
        for (uint32_t x = 0; x < kBanW; x++) { px[x] = 0xFFF26B1D; px[(kBanH - 1) * kBanW + x] = 0xFFF26B1D; }
        uint32_t x0 = (kBanW - cols * kCharW) / 2;
        for (uint32_t col = 0; col < cols; col++)
        {
            const char* g = GlyphRows(text[col]);
            for (uint32_t y = 0; y < 7; y++)
                for (uint32_t x = 0; x < 5; x++)
                    if (g[y * 5 + x] == '#') px[(5 + y) * kBanW + x0 + col * kCharW + x] = 0xFFFFFFFF;
        }
        VkTransition(cmd, s_banImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy bic{};
        bic.bufferRowLength = kBanW;
        bic.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        bic.imageExtent = { kBanW, kBanH, 1 };
        vkCmdCopyBufferToImage(cmd, s_banBuf.buffer, s_banImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
    }
    VkTransition(cmd, s_banImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const int W = int(extent.width), H = int(extent.height);
    const int sc = std::max(2, int(H / (kBanH * 14)));
    const int w = int(kBanW) * sc, h = int(kBanH) * sc;
    const int x0 = std::max(0, (W - w) / 2), y0 = std::max(0, H - h - H / 14);
    VkImageBlit b{};
    b.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    b.srcOffsets[1] = { int(kBanW), int(kBanH), 1 };
    b.dstSubresource = b.srcSubresource;
    b.dstOffsets[0] = { x0, y0, 0 };
    b.dstOffsets[1] = { std::min(x0 + w, W), std::min(y0 + h, H), 1 };
    vkCmdBlitImage(cmd, s_banImg.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_NEAREST);
}
