#include "app/studio_widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace studio::widgets {

namespace {

ImFont* gSansFont = nullptr;
ImFont* gMonoFont = nullptr;

float clampScale() {
    return std::max(ImGui::GetStyle().FontScaleDpi, 0.25f);
}

ImVec2 snapVec(ImVec2 p) {
    return {std::round(p.x), std::round(p.y)};
}

void renderFieldBorderAndNav(const ImRect& bb, ImGuiID id, bool hovered, bool active, bool hasError) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float scale = clampScale();
    const float rounding = ImGui::GetStyle().FrameRounding;
    ImVec4 borderCol = tokens::FieldBorder;
    if (hasError) {
        borderCol = tokens::Error;
    } else if (active) {
        borderCol = tokens::Accent;
    } else if (hovered) {
        borderCol = tokens::FieldBorderHover;
    }
    draw->AddRect(bb.Min, bb.Max, tokens::toU32(borderCol), rounding, 0, tokens::BorderHairline);
    ImGui::RenderNavCursor(bb, id);
    static_cast<void>(scale);
}

float beginSplitRow(const char* label, float extraRightW = 0.0f) {
    const float scale = clampScale();
    const float availW = ImGui::GetContentRegionAvail().x;
    const float gap = tokens::SpaceXs * scale;
    const float labelW = std::floor(availW * tokens::LabelColumnRatio);
    const float frameH = ImGui::GetFrameHeight();
    const float startY = ImGui::GetCursorPosY();

    ImGui::PushStyleColor(ImGuiCol_Text, tokens::Ink2);
    const ImVec2 screenPos = ImGui::GetCursorScreenPos();
    const char* labelEnd = ImGui::FindRenderedTextEnd(label);
    const ImVec2 textSz = ImGui::CalcTextSize(label, labelEnd, false);
    const float textY = screenPos.y + std::max(0.0f, (frameH - textSz.y) * 0.5f);
    ImGui::RenderTextEllipsis(
        ImGui::GetWindowDrawList(),
        ImVec2(screenPos.x, textY),
        ImVec2(screenPos.x + labelW - tokens::Space2Xs * scale, screenPos.y + frameH),
        screenPos.x + labelW - tokens::Space2Xs * scale,
        label,
        labelEnd,
        &textSz
    );
    ImGui::PopStyleColor();

    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + labelW, startY));
    const float controlW = std::max(40.0f * scale, availW - labelW - (extraRightW > 0.0f ? extraRightW + gap : 0.0f));
    ImGui::SetNextItemWidth(controlW);
    return controlW;
}

enum class StatusSeverity {
    Info,
    Ok,
    Warn,
    Error,
};

StatusSeverity classifyStatus(const std::string& text) {
    if (text.empty()) return StatusSeverity::Info;
    for (const char* kw : {"失败", "无效", "不支持", "无法", "错误", "不能", "需要", "请点击", "请输入", "Error", "error", "Failed", "failed"}) {
        if (text.find(kw) != std::string::npos) return StatusSeverity::Error;
    }
    for (const char* kw : {"未加载", "警告", "暂无", "Warning", "warning"}) {
        if (text.find(kw) != std::string::npos) return StatusSeverity::Warn;
    }
    for (const char* kw : {"已保存", "已读取", "已载入", "已导入", "已对焦", "对焦距离", "成片已保存"}) {
        if (text.find(kw) != std::string::npos) return StatusSeverity::Ok;
    }
    return StatusSeverity::Info;
}

} // namespace

void SetFonts(ImFont* sans, ImFont* mono) {
    gSansFont = sans;
    gMonoFont = mono;
}

ImFont* SansFont() {
    return gSansFont;
}

ImFont* MonoFont() {
    return gMonoFont ? gMonoFont : gSansFont;
}

float Scale() {
    return clampScale();
}

void VerticalDivider(float height) {
    const float scale = clampScale();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;
    const float h = height > 0.0f ? height : ImGui::GetFrameHeight();
    const ImVec2 p = snapVec(ImGui::GetCursorScreenPos());
    ImGui::Dummy(ImVec2(tokens::BorderHairline, h));
    window->DrawList->AddLine(
        ImVec2(p.x, p.y + tokens::Space3Xs * scale),
        ImVec2(p.x, p.y + h - tokens::Space3Xs * scale),
        tokens::toU32(tokens::Rule),
        tokens::BorderHairline
    );
}

void HorizontalDivider() {
    const float scale = clampScale();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;
    const float availW = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = snapVec(ImGui::GetCursorScreenPos());
    ImGui::Dummy(ImVec2(availW, tokens::BorderHairline));
    window->DrawList->AddLine(
        p,
        ImVec2(p.x + availW, p.y),
        tokens::toU32(tokens::Rule),
        tokens::BorderHairline
    );
    static_cast<void>(scale);
}

void SectionHeader(const char* title, bool topSpacing) {
    const float scale = clampScale();
    if (topSpacing) {
        ImGui::Dummy(ImVec2(0.0f, tokens::Space2Xs * scale));
    }
    ImGui::PushStyleColor(ImGuiCol_Text, tokens::Ink);
    ImGui::TextUnformatted(title);
    ImGui::PopStyleColor();

    const float availW = ImGui::GetContentRegionAvail().x;
    const ImVec2 p = snapVec(ImGui::GetCursorScreenPos());
    ImGui::GetWindowDrawList()->AddLine(
        p,
        ImVec2(p.x + availW, p.y),
        tokens::toU32(tokens::Rule),
        tokens::BorderHairline
    );
    ImGui::Dummy(ImVec2(0.0f, tokens::Space2Xs * scale));
}

bool CollapsibleSection(const char* title, bool defaultOpen, bool forceOpen) {
    const float scale = clampScale();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    ImGui::Dummy(ImVec2(0.0f, tokens::Space2Xs * scale));

    const ImGuiID id = window->GetID(title);
    ImGuiStorage* storage = window->DC.StateStorage;
    bool isOpen = storage->GetBool(id, defaultOpen);
    if (forceOpen) {
        isOpen = true;
        storage->SetBool(id, true);
    }

    const float availW = ImGui::GetContentRegionAvail().x;
    const float rowH = tokens::CollapsibleHeight * scale;
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + availW, pos.y + rowH));
    ImGui::ItemSize(bb.GetSize(), 0.0f);
    if (!ImGui::ItemAdd(bb, id)) {
        return isOpen;
    }

    bool hovered = false;
    bool held = false;
    if (ImGui::ButtonBehavior(bb, id, &hovered, &held)) {
        isOpen = !isOpen;
        storage->SetBool(id, isOpen);
    }

    ImDrawList* draw = window->DrawList;
    if (held && hovered) {
        draw->AddRectFilled(bb.Min, bb.Max, tokens::toU32(tokens::Paper3), tokens::RadiusInner * scale);
    } else if (hovered) {
        draw->AddRectFilled(bb.Min, bb.Max, tokens::toU32(tokens::Paper2Hi), tokens::RadiusInner * scale);
    }
    ImGui::RenderNavCursor(bb, id);

    const float chevSz = tokens::IconSizeSm * scale;
    const float chevPad = tokens::Space2Xs * scale;
    const ImVec2 chevCenter(bb.Min.x + chevPad + chevSz * 0.5f, (bb.Min.y + bb.Max.y) * 0.5f);
    const ImU32 chevCol = tokens::toU32(hovered ? tokens::Ink : tokens::Ink2);
    if (isOpen) {
        icons::IconChevronDown(draw, chevCenter, chevSz, chevCol, scale);
    } else {
        icons::IconChevronRight(draw, chevCenter, chevSz, chevCol, scale);
    }

    const char* titleEnd = ImGui::FindRenderedTextEnd(title);
    const ImVec2 textSz = ImGui::CalcTextSize(title, titleEnd, false);
    const float textX = bb.Min.x + chevPad + chevSz + tokens::SpaceXs * scale;
    const float textY = bb.Min.y + std::max(0.0f, (rowH - textSz.y) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_Text, tokens::Ink);
    ImGui::RenderTextClipped(
        ImVec2(textX, textY),
        ImVec2(bb.Max.x - tokens::Space2Xs * scale, bb.Max.y),
        title,
        titleEnd,
        &textSz,
        ImVec2(0.0f, 0.0f)
    );
    ImGui::PopStyleColor();

    const ImVec2 rulePos = snapVec(ImVec2(bb.Min.x, bb.Max.y));
    draw->AddLine(
        rulePos,
        ImVec2(rulePos.x + availW, rulePos.y),
        tokens::toU32(hovered ? tokens::Rule2 : tokens::Rule),
        tokens::BorderHairline
    );
    ImGui::Dummy(ImVec2(0.0f, tokens::Space2Xs * scale));
    return isOpen;
}

bool BeginWell(const char* id, float height) {
    const float scale = clampScale();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, tokens::Paper3);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, tokens::RadiusControl * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(tokens::WellPadding * scale, tokens::WellPadding * scale));
    ImGuiChildFlags childFlags = ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened;
    if (height <= 0.0f) {
        childFlags |= ImGuiChildFlags_AutoResizeY;
    }
    return ImGui::BeginChild(id, ImVec2(0.0f, height), childFlags, ImGuiWindowFlags_NoScrollbar);
}

void EndWell() {
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

namespace {

void resolveActiveToneColors(ActiveTone tone, bool hovered, ImVec4& bgCol, ImVec4& borderCol, ImVec4& fgCol) {
    switch (tone) {
    case ActiveTone::Cool:
        bgCol = tokens::CoolSoft;
        borderCol = tokens::Cool;
        fgCol = tokens::Cool;
        break;
    case ActiveTone::Neutral:
        bgCol = tokens::Paper2Hi;
        borderCol = hovered ? tokens::FieldBorder : tokens::Rule2;
        fgCol = tokens::Ink;
        break;
    case ActiveTone::Accent:
    default:
        bgCol = tokens::AccentSoft;
        borderCol = tokens::Accent;
        fgCol = tokens::Accent;
        break;
    }
}

bool drawStyledButton(
    const char* label,
    const ImVec2& sizeArg,
    bool primary,
    bool active,
    bool hasIcon,
    icons::IconKind icon,
    bool disabled,
    const char* disabledReason,
    ActiveTone activeTone
) {
    const float scale = clampScale();
    if (disabled) {
        ImGui::BeginDisabled(true);
    }

    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) {
        if (disabled) ImGui::EndDisabled();
        return false;
    }

    const ImGuiID id = window->GetID(label);
    const char* labelEnd = ImGui::FindRenderedTextEnd(label);
    const ImVec2 textSz = ImGui::CalcTextSize(label, labelEnd, false);
    const ImGuiStyle& style = ImGui::GetStyle();
    const float iconSize = tokens::IconSizeSm * scale;
    const float iconGap = hasIcon && textSz.x > 0.0f ? tokens::Space2Xs * scale : 0.0f;
    const float contentW = textSz.x + (hasIcon ? iconSize + iconGap : 0.0f);
    const float defaultH = tokens::ControlHeight * scale;
    const ImVec2 size(
        sizeArg.x > 0.0f ? sizeArg.x : (sizeArg.x < 0.0f ? ImGui::GetContentRegionAvail().x : contentW + style.FramePadding.x * 2.0f),
        sizeArg.y > 0.0f ? sizeArg.y : defaultH
    );

    const ImRect bb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + size.x, window->DC.CursorPos.y + size.y));
    const float textH = (labelEnd > label) ? textSz.y : ImGui::GetFontSize();
    const float textBaseOffset = std::max(0.0f, (size.y - textH) * 0.5f);
    ImGui::ItemSize(size, textBaseOffset);
    const bool added = ImGui::ItemAdd(bb, id);
    bool hovered = false;
    bool held = false;
    bool pressed = false;
    if (added) {
        pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
    }

    if (added) {
        ImVec4 bgCol = tokens::Paper2;
        ImVec4 borderCol = tokens::Rule2;
        ImVec4 fgCol = tokens::Ink;

        if (primary) {
            bgCol = (held && hovered) ? tokens::AccentActive : (hovered ? tokens::AccentHover : tokens::Accent);
            borderCol = bgCol;
            fgCol = tokens::AccentInk;
        } else if (active) {
            resolveActiveToneColors(activeTone, hovered, bgCol, borderCol, fgCol);
        } else {
            bgCol = (held && hovered) ? tokens::Paper3 : (hovered ? tokens::Paper2Hi : tokens::Paper2);
            borderCol = (held && hovered) ? tokens::Ink2 : (hovered ? tokens::FieldBorder : tokens::Rule2);
            fgCol = tokens::Ink;
        }

        if (disabled) {
            bgCol.w *= style.DisabledAlpha;
            borderCol.w *= style.DisabledAlpha;
            fgCol.w *= style.DisabledAlpha;
        }

        ImDrawList* draw = window->DrawList;
        const float yPressOffset = (!disabled && held && hovered && !primary) ? 1.0f : 0.0f;
        const ImRect visualBb(
            ImVec2(bb.Min.x, bb.Min.y + yPressOffset),
            ImVec2(bb.Max.x, bb.Max.y + yPressOffset)
        );
        draw->AddRectFilled(visualBb.Min, visualBb.Max, tokens::toU32(bgCol), style.FrameRounding);
        draw->AddRect(visualBb.Min, visualBb.Max, tokens::toU32(borderCol), style.FrameRounding, 0, tokens::BorderHairline);

        if (primary && ImGui::IsItemFocused() && GImGui->NavCursorVisible) {
            draw->AddRect(
                ImVec2(bb.Min.x - 1.0f, bb.Min.y - 1.0f),
                ImVec2(bb.Max.x + 1.0f, bb.Max.y + 1.0f),
                tokens::toU32(tokens::Paper3),
                style.FrameRounding + 1.0f,
                0,
                tokens::BorderHairline
            );
        }
        ImGui::RenderNavCursor(bb, id);

        const float startX = visualBb.Min.x + std::max(0.0f, (size.x - contentW) * 0.5f);
        float textX = startX;
        if (hasIcon) {
            const ImVec2 iconCenter(startX + iconSize * 0.5f, (visualBb.Min.y + visualBb.Max.y) * 0.5f);
            icons::draw_icon(draw, icon, iconCenter, iconSize, tokens::toU32(fgCol), scale);
            textX += iconSize + iconGap;
        }
        if (labelEnd > label) {
            const float textY = visualBb.Min.y + std::max(0.0f, (size.y - textSz.y) * 0.5f);
            ImGui::PushStyleColor(ImGuiCol_Text, fgCol);
            ImGui::RenderTextClipped(
                ImVec2(textX, textY),
                visualBb.Max,
                label,
                labelEnd,
                &textSz,
                ImVec2(0.0f, 0.0f)
            );
            ImGui::PopStyleColor();
        }
    }

    if (disabled) {
        if (disabledReason && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip("%s", disabledReason);
        }
        ImGui::EndDisabled();
    }
    return pressed;
}

} // namespace

bool PrimaryButton(
    const char* label,
    const ImVec2& size,
    bool hasIcon,
    icons::IconKind icon,
    bool disabled,
    const char* disabledReason
) {
    return drawStyledButton(label, size, true, false, hasIcon, icon, disabled, disabledReason, ActiveTone::Accent);
}

bool SecondaryButton(
    const char* label,
    const ImVec2& size,
    bool active,
    bool hasIcon,
    icons::IconKind icon,
    bool disabled,
    const char* disabledReason,
    ActiveTone activeTone
) {
    return drawStyledButton(label, size, false, active, hasIcon, icon, disabled, disabledReason, activeTone);
}

bool IconButtonCompact(
    const char* id,
    icons::IconKind icon,
    const ImVec2& size,
    bool active,
    bool disabled,
    const char* tooltip,
    const char* disabledReason,
    ActiveTone activeTone
) {
    const float scale = clampScale();
    if (disabled) {
        ImGui::BeginDisabled(true);
    }

    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) {
        if (disabled) ImGui::EndDisabled();
        return false;
    }

    const ImGuiID itemId = window->GetID(id);
    const ImRect bb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + size.x, window->DC.CursorPos.y + size.y));
    ImGui::ItemSize(size, -1.0f);
    const bool added = ImGui::ItemAdd(bb, itemId);
    bool hovered = false;
    bool held = false;
    bool pressed = false;
    if (added) {
        pressed = ImGui::ButtonBehavior(bb, itemId, &hovered, &held);
        const ImGuiStyle& style = ImGui::GetStyle();
        ImVec4 bgCol = (held && hovered) ? tokens::Paper3 : (hovered ? tokens::Paper2Hi : tokens::Paper2);
        ImVec4 borderCol = hovered ? tokens::FieldBorder : tokens::Rule2;
        ImVec4 fgCol = hovered ? tokens::Ink : tokens::Ink2;
        if (active) {
            resolveActiveToneColors(activeTone, hovered, bgCol, borderCol, fgCol);
        }
        if (disabled) {
            bgCol.w *= style.DisabledAlpha;
            borderCol.w *= style.DisabledAlpha;
            fgCol.w *= style.DisabledAlpha;
        }
        ImDrawList* draw = window->DrawList;
        draw->AddRectFilled(bb.Min, bb.Max, tokens::toU32(bgCol), style.FrameRounding);
        draw->AddRect(bb.Min, bb.Max, tokens::toU32(borderCol), style.FrameRounding, 0, tokens::BorderHairline);
        ImGui::RenderNavCursor(bb, itemId);
        const ImVec2 center((bb.Min.x + bb.Max.x) * 0.5f, (bb.Min.y + bb.Max.y) * 0.5f);
        icons::draw_icon(draw, icon, center, tokens::IconSizeSm * scale, tokens::toU32(fgCol), scale);
    }

    const char* tip = (disabled && disabledReason) ? disabledReason : tooltip;
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        ImGui::SetItemTooltip("%s", tip);
    }
    if (disabled) {
        ImGui::EndDisabled();
    }
    return pressed;
}

bool RailIconButton(
    const char* id,
    icons::IconKind icon,
    bool active,
    const char* tooltip,
    ActiveTone activeTone
) {
    const float scale = clampScale();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const float visSize = tokens::RailButtonSize * scale;
    const float hitSize = tokens::RailHitTargetSize * scale;
    const float expand = std::max(0.0f, (hitSize - visSize) * 0.5f);

    const ImGuiID itemId = window->GetID(id);
    const ImRect visBb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + visSize, window->DC.CursorPos.y + visSize));
    const ImRect hitBb(
        ImVec2(visBb.Min.x - expand, visBb.Min.y - expand),
        ImVec2(visBb.Max.x + expand, visBb.Max.y + expand)
    );
    ImGui::ItemSize(visBb.GetSize(), 0.0f);
    if (!ImGui::ItemAdd(visBb, itemId)) return false;

    bool hovered = false;
    bool held = false;
    const bool pressed = ImGui::ButtonBehavior(hitBb, itemId, &hovered, &held);

    ImVec4 bgCol = tokens::Paper;
    ImVec4 fgCol = tokens::Ink2;
    bool hasBorder = false;
    ImVec4 borderCol = tokens::Transparent;

    if (active) {
        resolveActiveToneColors(activeTone, hovered, bgCol, borderCol, fgCol);
        hasBorder = true;
    } else if (held && hovered) {
        bgCol = tokens::Paper3;
        fgCol = tokens::Ink;
        hasBorder = true;
        borderCol = tokens::Rule2;
    } else if (hovered) {
        bgCol = tokens::Paper2Hi;
        fgCol = tokens::Ink;
    }

    ImDrawList* draw = window->DrawList;
    const float rounding = tokens::RadiusControl * scale;
    draw->AddRectFilled(visBb.Min, visBb.Max, tokens::toU32(bgCol), rounding);
    if (hasBorder) {
        draw->AddRect(visBb.Min, visBb.Max, tokens::toU32(borderCol), rounding, 0, tokens::BorderHairline);
    }
    ImGui::RenderNavCursor(visBb, itemId);

    const ImVec2 center((visBb.Min.x + visBb.Max.x) * 0.5f, (visBb.Min.y + visBb.Max.y) * 0.5f);
    icons::draw_icon(draw, icon, center, tokens::IconSizeLg * scale, tokens::toU32(fgCol), scale);

    if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        ImGui::SetItemTooltip("%s", tooltip);
    }
    return pressed;
}

bool RailTargetButton(
    const char* id,
    const char* label,
    const char* tooltip
) {
    const float scale = clampScale();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const float w = tokens::RailTargetWidth * scale;
    const float h = tokens::RailTargetHeight * scale;
    const ImGuiID itemId = window->GetID(id);
    const ImRect bb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + w, window->DC.CursorPos.y + h));
    ImGui::ItemSize(bb.GetSize(), 0.0f);
    if (!ImGui::ItemAdd(bb, itemId)) return false;

    bool hovered = false;
    bool held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, itemId, &hovered, &held);

    const ImVec4 bgCol = (held && hovered) ? tokens::Paper3 : (hovered ? tokens::Paper2Hi : tokens::Paper2);
    const ImVec4 borderCol = hovered ? tokens::FieldBorder : tokens::Rule2;
    const ImVec4 fgCol = hovered ? tokens::Ink : tokens::Ink2;

    ImDrawList* draw = window->DrawList;
    const float rounding = tokens::RadiusControl * scale;
    draw->AddRectFilled(bb.Min, bb.Max, tokens::toU32(bgCol), rounding);
    draw->AddRect(bb.Min, bb.Max, tokens::toU32(borderCol), rounding, 0, tokens::BorderHairline);
    ImGui::RenderNavCursor(bb, itemId);

    ImGui::PushFont(gSansFont, tokens::FontSizeXs);
    const ImVec2 textSz = ImGui::CalcTextSize(label);
    const float iconSize = tokens::SpaceXs * scale;
    const float totalW = textSz.x + tokens::Space3Xs * scale + iconSize;
    const float textX = bb.Min.x + std::max(tokens::Space3Xs * scale, (w - totalW) * 0.5f);
    const float textY = bb.Min.y + std::max(0.0f, (h - textSz.y) * 0.5f);
    draw->AddText(ImVec2(textX, textY), tokens::toU32(fgCol), label);
    const ImVec2 chevCenter(bb.Max.x - tokens::Space2Xs * scale - iconSize * 0.5f, (bb.Min.y + bb.Max.y) * 0.5f);
    icons::IconChevronDown(draw, chevCenter, iconSize, tokens::toU32(tokens::Muted), scale);
    ImGui::PopFont();

    if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
        ImGui::SetItemTooltip("%s", tooltip);
    }
    return pressed;
}

bool LabeledSliderFloat(
    const char* label,
    float* v,
    float vMin,
    float vMax,
    const char* format,
    ImGuiSliderFlags flags,
    const char* resetLabel,
    float resetValue
) {
    const float scale = clampScale();
    ImGui::PushID(label);
    const float controlW = beginSplitRow(label, 0.0f);

    const float cellGap = tokens::Space2Xs * scale;
    const float resetBtnW = resetLabel ? (tokens::SliderResetBtnWidth * scale) : 0.0f;
    const float resetReserve = resetLabel ? (resetBtnW + cellGap) : 0.0f;
    const float availCtrlW = controlW - resetReserve;
    const char* effectiveFmt = format ? format : "%.3f";

    char minBuf[64], maxBuf[64];
    std::snprintf(minBuf, sizeof(minBuf), effectiveFmt, vMin);
    std::snprintf(maxBuf, sizeof(maxBuf), effectiveFmt, vMax);
    ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
    const float measuredTextW = std::max(
        ImGui::CalcTextSize(minBuf).x,
        ImGui::CalcTextSize(maxBuf).x
    );
    ImGui::PopFont();

    const float neededReadoutW = measuredTextW + 2.0f * tokens::Space2Xs * scale + 2.0f * scale;
    const float minTrack = tokens::SliderTrackMinW * scale;
    const float minReadoutHard = 36.0f * scale;
    const float maxAllowed = std::max(minReadoutHard, availCtrlW - cellGap - minTrack);
    const float readoutW = std::clamp(
        std::max(tokens::SliderReadoutMinW * scale, neededReadoutW),
        minReadoutHard,
        maxAllowed
    );
    const float trackW = std::max(minTrack, availCtrlW - readoutW - cellGap);
    const float rowH = tokens::ControlHeight * scale;

    bool changed = false;
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (!window->SkipItems) {
        ImGuiContext& g = *GImGui;
        const ImGuiStyle& style = g.Style;
        const ImGuiID trackId = window->GetID("##track");
        const ImVec2 trackPos = window->DC.CursorPos;
        const ImRect trackBb(trackPos, ImVec2(trackPos.x + trackW, trackPos.y + rowH));
        const bool tempInputAllowed = (flags & ImGuiSliderFlags_NoInput) == 0;
        const bool isDisabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
        const float alphaMul = isDisabled ? style.DisabledAlpha : 1.0f;

        ImGui::ItemSize(trackBb.GetSize(), style.FramePadding.y);
        if (ImGui::ItemAdd(trackBb, trackId, &trackBb, tempInputAllowed ? ImGuiItemFlags_Inputable : 0)) {
            const bool hovered = ImGui::ItemHoverable(trackBb, trackId, g.LastItemData.ItemFlags);
            bool tempInputIsActive = tempInputAllowed && ImGui::TempInputIsActive(trackId);
            if (!tempInputIsActive) {
                const bool clicked = hovered && ImGui::IsMouseClicked(0, ImGuiInputFlags_None, trackId);
                const bool makeActive = (clicked || g.NavActivateId == trackId);
                if (makeActive && clicked) {
                    ImGui::SetKeyOwner(ImGuiKey_MouseLeft, trackId);
                }
                if (makeActive && tempInputAllowed) {
                    if ((clicked && g.IO.KeyCtrl) ||
                        (g.NavActivateId == trackId && (g.NavActivateFlags & ImGuiActivateFlags_PreferInput))) {
                        tempInputIsActive = true;
                    }
                }
                if (makeActive) {
                    std::memcpy(&g.ActiveIdValueOnActivation, v, sizeof(float));
                }
                if (makeActive && !tempInputIsActive) {
                    ImGui::SetActiveID(trackId, window);
                    ImGui::SetFocusID(trackId, window);
                    ImGui::FocusWindow(window);
                    g.ActiveIdUsingNavDirMask |= (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right);
                }
            }

            if (tempInputIsActive) {
                const bool clampEnabled = (flags & ImGuiSliderFlags_ClampOnInput) != 0;
                ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
                const float monoPadY = std::max(0.0f, (tokens::ControlHeight - tokens::FontSizeSm) * 0.5f * scale);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tokens::Space2Xs * scale, monoPadY));
                changed = ImGui::TempInputScalar(
                    trackBb,
                    trackId,
                    "##track",
                    ImGuiDataType_Float,
                    v,
                    effectiveFmt,
                    clampEnabled ? &vMin : nullptr,
                    clampEnabled ? &vMax : nullptr
                );
                ImGui::PopStyleVar();
                ImGui::PopFont();
            } else {
                ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, tokens::SliderGrabRadius * 2.0f * scale);
                ImRect grabBb;
                if (resetLabel && hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !g.IO.KeyCtrl && !isDisabled) {
                    if (*v != resetValue) {
                        *v = resetValue;
                        changed = true;
                        ImGui::MarkItemEdited(trackId);
                    }
                    ImGui::ClearActiveID();
                    // Compute grabBb cleanly after reset without modifying *v.
                    ImGui::SliderBehavior(trackBb, 0, ImGuiDataType_Float, v, &vMin, &vMax, effectiveFmt, flags | ImGuiSliderFlags_ReadOnly, &grabBb);
                } else {
                    const bool sliderChanged = ImGui::SliderBehavior(
                        trackBb,
                        trackId,
                        ImGuiDataType_Float,
                        v,
                        &vMin,
                        &vMax,
                        effectiveFmt,
                        flags,
                        &grabBb
                    );
                    if (sliderChanged) {
                        ImGui::MarkItemEdited(trackId);
                        changed = true;
                    }
                }
                ImGui::PopStyleVar();

                const bool active = (g.ActiveId == trackId);
                ImDrawList* draw = window->DrawList;
                const float trackH = tokens::SliderTrackHeight * scale;
                const float centerY = (trackBb.Min.y + trackBb.Max.y) * 0.5f;
                const ImRect visTrackBb(
                    ImVec2(trackBb.Min.x, centerY - trackH * 0.5f),
                    ImVec2(trackBb.Max.x, centerY + trackH * 0.5f)
                );
                const float trackRounding = trackH * 0.5f;

                ImVec4 trackBg = tokens::Paper3;
                ImVec4 trackBorder = active ? tokens::Accent : (hovered ? tokens::FieldBorderHover : tokens::Rule2);
                ImVec4 fillCol = (active || hovered) ? tokens::AccentHover : tokens::Accent;
                ImVec4 grabCol = active ? tokens::AccentHover : (hovered ? tokens::AccentHover : tokens::Accent);
                ImVec4 haloCol = tokens::Paper3;
                trackBg.w *= alphaMul;
                trackBorder.w *= alphaMul;
                fillCol.w *= alphaMul;
                grabCol.w *= alphaMul;
                haloCol.w *= alphaMul;

                draw->AddRectFilled(visTrackBb.Min, visTrackBb.Max, tokens::toU32(trackBg), trackRounding);
                if (grabBb.Max.x > grabBb.Min.x) {
                    const float grabCenterX = std::clamp(
                        (grabBb.Min.x + grabBb.Max.x) * 0.5f,
                        visTrackBb.Min.x,
                        visTrackBb.Max.x
                    );
                    if (grabCenterX > visTrackBb.Min.x + 1.0f) {
                        draw->AddRectFilled(
                            visTrackBb.Min,
                            ImVec2(grabCenterX, visTrackBb.Max.y),
                            tokens::toU32(fillCol),
                            trackRounding
                        );
                    }
                    draw->AddRect(visTrackBb.Min, visTrackBb.Max, tokens::toU32(trackBorder), trackRounding, 0, tokens::BorderHairline);
                    const float grabR = tokens::SliderGrabRadius * scale;
                    draw->AddCircleFilled(ImVec2(grabCenterX, centerY), grabR + 1.5f * scale, tokens::toU32(haloCol), 16);
                    draw->AddCircleFilled(ImVec2(grabCenterX, centerY), grabR, tokens::toU32(grabCol), 16);
                } else {
                    draw->AddRect(visTrackBb.Min, visTrackBb.Max, tokens::toU32(trackBorder), trackRounding, 0, tokens::BorderHairline);
                }
                ImGui::RenderNavCursor(trackBb, trackId);
            }
        }
    }

    if (resetLabel) {
        ImGui::SameLine(0.0f, cellGap);
        if (IconButtonCompact(
                "##reset",
                icons::IconKind::Undo,
                ImVec2(resetBtnW, rowH),
                false,
                false,
                resetLabel
            )) {
            *v = resetValue;
            changed = true;
        }
    }

    ImGui::SameLine(0.0f, cellGap);
    ImGui::SetNextItemWidth(readoutW);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
    const float monoPadY = std::max(0.0f, (tokens::ControlHeight - tokens::FontSizeSm) * 0.5f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tokens::Space2Xs * scale, monoPadY));
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const float dragSpeed = std::max(0.001f, std::abs(vMax - vMin) / 200.0f);
    if (ImGui::DragFloat("##num", v, dragSpeed, vMin, vMax, effectiveFmt, flags)) {
        changed = true;
    }
    const ImRect numBb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool numHovered = ImGui::IsItemHovered();
    const bool numActive = ImGui::IsItemActive();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    ImGui::PopItemFlag();

    if (numHovered || numActive) {
        renderFieldBorderAndNav(numBb, ImGui::GetItemID(), numHovered, numActive, false);
    }

    ImGui::PopID();
    return changed;
}

bool LabeledDragFloat(
    const char* label,
    float* v,
    float vSpeed,
    float vMin,
    float vMax,
    const char* format
) {
    const float scale = clampScale();
    ImGui::PushID(label);
    beginSplitRow(label);

    ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
    const float monoPadY = std::max(0.0f, (tokens::ControlHeight - tokens::FontSizeSm) * 0.5f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tokens::SpaceXs * scale, monoPadY));
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const bool changed = ImGui::DragFloat("##val", v, vSpeed, vMin, vMax, format);
    const ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();

    if (hovered || active) {
        renderFieldBorderAndNav(bb, ImGui::GetItemID(), hovered, active, false);
    }

    ImGui::PopID();
    return changed;
}

bool LabeledDragFloat3(
    const char* label,
    float v[3],
    float vSpeed,
    float vMin,
    float vMax,
    const char* format
) {
    const float scale = clampScale();
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_Text, tokens::Ink2);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - tokens::Space2Xs * scale);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
    const float monoPadY = std::max(0.0f, (tokens::ControlHeight - tokens::FontSizeSm) * 0.5f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tokens::SpaceXs * scale, monoPadY));
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const bool changed = ImGui::DragFloat3("##val", v, vSpeed, vMin, vMax, format);
    const ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();

    if (hovered || active) {
        renderFieldBorderAndNav(bb, ImGui::GetItemID(), hovered, active, false);
    }

    ImGui::PopID();
    return changed;
}

bool LabeledCombo(
    const char* label,
    int* currentItem,
    const char* const items[],
    int itemsCount
) {
    ImGui::PushID(label);
    beginSplitRow(label);
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const bool changed = ImGui::Combo("##val", currentItem, items, itemsCount);
    const ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor();
    if (hovered || active) {
        renderFieldBorderAndNav(bb, ImGui::GetItemID(), hovered, active, false);
    }
    ImGui::PopID();
    return changed;
}

bool BeginLabeledCombo(const char* label, const char* previewValue) {
    ImGui::PushID(label);
    beginSplitRow(label);
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const bool open = ImGui::BeginCombo("##val", previewValue);
    const ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor();
    if (hovered || active) {
        renderFieldBorderAndNav(bb, ImGui::GetItemID(), hovered, active, false);
    }
    if (!open) {
        ImGui::PopID();
    }
    return open;
}

void EndLabeledCombo() {
    ImGui::EndCombo();
    ImGui::PopID();
}

bool LabeledInputInt(
    const char* label,
    int* v,
    int step,
    int stepFast,
    const char* unitSuffix
) {
    static_cast<void>(step);
    static_cast<void>(stepFast);
    const float scale = clampScale();
    ImGui::PushID(label);

    float suffixW = 0.0f;
    if (unitSuffix && unitSuffix[0] != '\0') {
        ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
        suffixW = ImGui::CalcTextSize(unitSuffix).x;
        ImGui::PopFont();
    }
    beginSplitRow(label, suffixW);

    ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
    const float monoPadY = std::max(0.0f, (tokens::ControlHeight - tokens::FontSizeSm) * 0.5f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tokens::SpaceXs * scale, monoPadY));
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const bool changed = ImGui::InputInt("##val", v, 0, 0);
    const ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();

    if (hovered || active) {
        renderFieldBorderAndNav(bb, ImGui::GetItemID(), hovered, active, false);
    }

    if (unitSuffix && unitSuffix[0] != '\0') {
        ImGui::SameLine(0.0f, tokens::SpaceXs * scale);
        ImGui::AlignTextToFramePadding();
        ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
        ImGui::PushStyleColor(ImGuiCol_Text, tokens::Muted);
        ImGui::TextUnformatted(unitSuffix);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    ImGui::PopID();
    return changed;
}

bool LabeledCheckbox(
    const char* label,
    bool* v,
    const char* hint
) {
    const float scale = clampScale();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    bool changed = false;
    if (!window->SkipItems) {
        ImGuiContext& g = *GImGui;
        const ImGuiStyle& style = g.Style;
        const ImGuiID id = window->GetID(label);
        const char* labelEnd = ImGui::FindRenderedTextEnd(label);
        const ImVec2 labelSz = ImGui::CalcTextSize(label, labelEnd, false);

        const float boxSz = tokens::CheckboxSize * scale;
        const float rowH = tokens::ControlHeight * scale;
        const float gap = tokens::SpaceXs * scale;
        const float hitW = boxSz + (labelSz.x > 0.0f ? gap + labelSz.x : 0.0f);
        const ImVec2 pos = window->DC.CursorPos;
        const ImRect totalBb(pos, ImVec2(pos.x + hitW, pos.y + rowH));

        ImGui::ItemSize(totalBb.GetSize(), style.FramePadding.y);
        if (ImGui::ItemAdd(totalBb, id)) {
            bool hovered = false;
            bool held = false;
            if (ImGui::ButtonBehavior(totalBb, id, &hovered, &held)) {
                *v = !(*v);
                changed = true;
                ImGui::MarkItemEdited(id);
            }

            const bool isDisabled = (g.CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
            const float alphaMul = isDisabled ? style.DisabledAlpha : 1.0f;
            const float boxY = pos.y + (rowH - boxSz) * 0.5f;
            const ImRect boxBb(ImVec2(pos.x, boxY), ImVec2(pos.x + boxSz, boxY + boxSz));
            const float rounding = tokens::RadiusInner * scale;

            ImVec4 bgCol = tokens::Paper3;
            ImVec4 borderCol = tokens::FieldBorder;
            if (*v) {
                bgCol = (held && hovered) ? tokens::AccentActive
                    : (hovered ? tokens::AccentHover : style.Colors[ImGuiCol_CheckboxSelectedBg]);
                borderCol = bgCol;
            } else {
                bgCol = (held && hovered) ? tokens::Paper2Hi : (hovered ? tokens::Paper : tokens::Paper3);
                borderCol = hovered ? tokens::FieldBorderHover : tokens::FieldBorder;
            }
            ImVec4 checkCol = style.Colors[ImGuiCol_CheckMark];
            ImVec4 textCol = tokens::Ink2;
            bgCol.w *= alphaMul;
            borderCol.w *= alphaMul;
            checkCol.w *= alphaMul;
            textCol.w *= alphaMul;

            ImDrawList* draw = window->DrawList;
            ImGui::RenderNavCursor(totalBb, id);
            draw->AddRectFilled(boxBb.Min, boxBb.Max, tokens::toU32(bgCol), rounding);
            draw->AddRect(boxBb.Min, boxBb.Max, tokens::toU32(borderCol), rounding, 0, tokens::BorderHairline);
            if (*v) {
                const float checkPad = std::max(1.0f, std::floor(boxSz * 0.22f));
                ImGui::RenderCheckMark(
                    draw,
                    ImVec2(boxBb.Min.x + checkPad, boxBb.Min.y + checkPad),
                    tokens::toU32(checkCol),
                    boxSz - checkPad * 2.0f
                );
            }
            if (labelEnd > label) {
                const float textY = pos.y + std::max(0.0f, (rowH - labelSz.y) * 0.5f);
                ImGui::PushStyleColor(ImGuiCol_Text, textCol);
                ImGui::RenderText(ImVec2(boxBb.Max.x + gap, textY), label, labelEnd, false);
                ImGui::PopStyleColor();
            }
        }
    }

    if (hint) {
        ImGui::PushFont(gSansFont, tokens::FontSizeXs);
        ImGui::PushStyleColor(ImGuiCol_Text, tokens::Muted);
        const float indentW = (tokens::CheckboxSize + tokens::SpaceXs) * scale;
        ImGui::Indent(indentW);
        ImGui::TextWrapped("%s", hint);
        ImGui::Unindent(indentW);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    return changed;
}

bool ColorEdit3Linear(
    const char* label,
    glm::vec3* linearColor,
    ImGuiColorEditFlags flags
) {
    const float scale = clampScale();
    ImGui::PushID(label);
    beginSplitRow(label);
    glm::vec3 srgb = tokens::linearToSrgb(*linearColor);
    float raw[3] = {srgb.r, srgb.g, srgb.b};
    ImGui::PushFont(MonoFont(), tokens::FontSizeSm);
    const float monoPadY = std::max(0.0f, (tokens::ControlHeight - tokens::FontSizeSm) * 0.5f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tokens::SpaceXs * scale, monoPadY));
    ImGui::PushStyleColor(ImGuiCol_Border, tokens::FieldBorder);
    const bool changed = ImGui::ColorEdit3("##val", raw, flags | ImGuiColorEditFlags_NoColorMarkers);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    if (changed) {
        *linearColor = tokens::srgbToLinear({raw[0], raw[1], raw[2]});
    }
    ImGui::PopID();
    return changed;
}

bool LabeledInputText(
    const char* label,
    char* buf,
    std::size_t bufSize,
    const char* placeholder,
    bool hasError,
    const char* helperOrErrorText
) {
    const float scale = clampScale();
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_Text, tokens::Ink2);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - tokens::Space2Xs * scale);
    ImGui::SetNextItemWidth(-FLT_MIN);

    ImGui::PushStyleColor(ImGuiCol_FrameBg, hasError ? tokens::ErrorSoft : tokens::Paper3);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, hasError ? tokens::ErrorSoft : tokens::Paper);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, hasError ? tokens::ErrorSoft : tokens::Paper2Hi);
    ImGui::PushStyleColor(ImGuiCol_Border, hasError ? tokens::Error : tokens::FieldBorder);

    const bool changed = ImGui::InputTextWithHint("##val", placeholder ? placeholder : "", buf, bufSize);
    const ImRect bb(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGui::PopStyleColor(4);

    if (hasError || hovered || active) {
        renderFieldBorderAndNav(bb, ImGui::GetItemID(), hovered, active, hasError);
    }

    ImGui::PushFont(gSansFont, tokens::FontSizeXs);
    const float lineH = ImGui::GetTextLineHeight();
    const ImVec2 helperPos = ImGui::GetCursorScreenPos();
    const float availW = ImGui::GetContentRegionAvail().x;
    if (helperOrErrorText && helperOrErrorText[0] != '\0') {
        if (hasError) {
            const float iconSz = tokens::FontSizeXs * scale;
            const ImVec2 iconCenter(helperPos.x + iconSz * 0.5f, helperPos.y + lineH * 0.5f);
            icons::IconError(ImGui::GetWindowDrawList(), iconCenter, iconSz, tokens::toU32(tokens::Error), scale);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + iconSz + tokens::Space2Xs * scale);
            ImGui::PushStyleColor(ImGuiCol_Text, tokens::Error);
            ImGui::TextWrapped("%s", helperOrErrorText);
            ImGui::PopStyleColor();
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, tokens::Muted);
            ImGui::TextWrapped("%s", helperOrErrorText);
            ImGui::PopStyleColor();
        }
    } else {
        ImGui::Dummy(ImVec2(availW, lineH));
    }
    ImGui::PopFont();

    ImGui::PopID();
    return changed;
}

int LightStatusStrip(
    const char* const names[3],
    const bool enabled[3],
    const float intensities[3],
    int selectedIndex
) {
    const float scale = clampScale();
    const float availW = ImGui::GetContentRegionAvail().x;
    const float gap = tokens::SpaceXs * scale;
    const float cellW = std::floor((availW - gap * 2.0f) / 3.0f);
    const float cellH = tokens::ControlHeight * scale + tokens::Space2Xs * scale;
    int nextSelected = selectedIndex;

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float rounding = tokens::RadiusControl * scale;

    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, gap);
        ImGui::PushID(i);
        ImGuiWindow* window = ImGui::GetCurrentWindow();
        const ImGuiID id = window->GetID("##lightCell");
        const ImRect bb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + cellW, window->DC.CursorPos.y + cellH));
        ImGui::ItemSize(bb.GetSize(), 0.0f);
        if (ImGui::ItemAdd(bb, id)) {
            bool hovered = false;
            bool held = false;
            if (ImGui::ButtonBehavior(bb, id, &hovered, &held)) {
                nextSelected = i;
            }
            const bool isSel = (i == selectedIndex);
            const ImVec4 bg = isSel ? tokens::AccentSoft : ((held && hovered) ? tokens::Paper3 : (hovered ? tokens::Paper2Hi : tokens::Paper3));
            const ImVec4 border = isSel ? tokens::Accent : (hovered ? tokens::FieldBorder : tokens::Rule);
            draw->AddRectFilled(bb.Min, bb.Max, tokens::toU32(bg), rounding);
            draw->AddRect(bb.Min, bb.Max, tokens::toU32(border), rounding, 0, tokens::BorderHairline);
            ImGui::RenderNavCursor(bb, id);

            char badge[16];
            if (enabled[i]) {
                std::snprintf(badge, sizeof(badge), "%.1f", intensities[i]);
            } else {
                std::snprintf(badge, sizeof(badge), "OFF");
            }

            const ImVec2 nameSz = ImGui::CalcTextSize(names[i]);
            ImGui::PushFont(MonoFont(), tokens::FontSizeXs);
            const ImVec2 badgeSz = ImGui::CalcTextSize(badge);
            ImGui::PopFont();

            const float padX = tokens::Space2Xs * scale;
            const float nameY = bb.Min.y + std::max(0.0f, (cellH - nameSz.y) * 0.5f);
            const float badgeY = bb.Min.y + std::max(0.0f, (cellH - badgeSz.y) * 0.5f);
            draw->AddText(
                ImVec2(bb.Min.x + padX, nameY),
                tokens::toU32(isSel ? tokens::Accent : (enabled[i] ? tokens::Ink : tokens::Muted)),
                names[i]
            );
            ImGui::PushFont(MonoFont(), tokens::FontSizeXs);
            draw->AddText(
                ImVec2(bb.Max.x - padX - badgeSz.x, badgeY),
                tokens::toU32(enabled[i] ? tokens::Cool : tokens::Muted),
                badge
            );
            ImGui::PopFont();
        }
        ImGui::PopID();
    }

    return nextSelected;
}

void ProgressBarAccent(float fraction, float width) {
    const float scale = clampScale();
    const float clamped = std::clamp(fraction, 0.0f, 1.0f);
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return;

    const float availW = width > 0.0f ? width : ImGui::GetContentRegionAvail().x;
    const float barH = tokens::ProgressBarHeight * scale;
    const ImRect bb(window->DC.CursorPos, ImVec2(window->DC.CursorPos.x + availW, window->DC.CursorPos.y + barH));
    ImGui::ItemSize(bb.GetSize(), 0.0f);
    if (!ImGui::ItemAdd(bb, window->GetID("##progressAccent"))) return;

    ImDrawList* draw = window->DrawList;
    const float rounding = barH * 0.5f;
    draw->AddRectFilled(bb.Min, bb.Max, tokens::toU32(tokens::Paper3), rounding);
    if (clamped > 0.0f) {
        const float fillW = std::max(barH, availW * clamped);
        draw->AddRectFilled(bb.Min, ImVec2(bb.Min.x + fillW, bb.Max.y), tokens::toU32(tokens::Accent), rounding);
    }
}

void StatusBar(const std::string& statusText) {
    const float scale = clampScale();
    const float height = tokens::StatusBarHeight * scale;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, tokens::Paper);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(tokens::SpaceSm * scale, 0.0f));
    if (ImGui::BeginChild("##statusBar", ImVec2(0.0f, height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const ImVec2 winPos = ImGui::GetWindowPos();
        const ImVec2 winSize = ImGui::GetWindowSize();
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddLine(
            snapVec(winPos),
            snapVec(ImVec2(winPos.x + winSize.x, winPos.y)),
            tokens::toU32(tokens::Rule),
            tokens::BorderHairline
        );

        const StatusSeverity sev = classifyStatus(statusText);
        icons::IconKind icon = icons::IconKind::Aperture;
        ImVec4 fg = tokens::Ink2;
        switch (sev) {
        case StatusSeverity::Error:
            icon = icons::IconKind::Error;
            fg = tokens::Error;
            break;
        case StatusSeverity::Warn:
            icon = icons::IconKind::Warn;
            fg = tokens::Warn;
            break;
        case StatusSeverity::Ok:
            icon = icons::IconKind::Check;
            fg = tokens::Ok;
            break;
        case StatusSeverity::Info:
        default:
            icon = icons::IconKind::Aperture;
            fg = tokens::Muted;
            break;
        }

        const float padX = tokens::SpaceSm * scale;
        const float iconSz = tokens::IconSizeSm * scale;
        const ImVec2 iconCenter(winPos.x + padX + iconSz * 0.5f, winPos.y + winSize.y * 0.5f);
        icons::draw_icon(draw, icon, iconCenter, iconSz, tokens::toU32(fg), scale);

        const float textX = winPos.x + padX + iconSz + tokens::SpaceXs * scale;
        const float maxTextX = winPos.x + winSize.x - padX;
        ImGui::PushFont(gSansFont, tokens::FontSizeXs);
        const float textH = ImGui::GetTextLineHeight();
        const float textY = winPos.y + std::max(0.0f, (winSize.y - textH) * 0.5f);
        const char* begin = statusText.c_str();
        const char* end = begin + statusText.size();
        const ImVec2 textSz = ImGui::CalcTextSize(begin, end);
        ImGui::PushStyleColor(ImGuiCol_Text, sev == StatusSeverity::Info ? tokens::Ink2 : fg);
        ImGui::RenderTextEllipsis(
            draw,
            ImVec2(textX, textY),
            ImVec2(maxTextX, textY + textH),
            maxTextX,
            begin,
            end,
            &textSz
        );
        ImGui::PopStyleColor();
        ImGui::PopFont();

        ImGui::SetCursorScreenPos(winPos);
        ImGui::InvisibleButton("##statusHover", winSize);
        if (!statusText.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip("%s", statusText.c_str());
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

} // namespace studio::widgets
