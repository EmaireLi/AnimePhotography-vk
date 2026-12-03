#pragma once

#include "app/studio_icons.h"
#include "app/studio_tokens.h"

#include <glm/glm.hpp>
#include <imgui.h>

#include <cstddef>
#include <string>

namespace studio::widgets {

void SetFonts(ImFont* sans, ImFont* mono);
ImFont* SansFont();
ImFont* MonoFont();
float Scale();

enum class ActiveTone {
    Accent,
    Cool,
    Neutral,
};

void VerticalDivider(float height = 0.0f);
void HorizontalDivider();
void SectionHeader(const char* title, bool topSpacing = true);
bool CollapsibleSection(const char* title, bool defaultOpen = false, bool forceOpen = false);

bool BeginWell(const char* id, float height = 0.0f);
void EndWell();

bool PrimaryButton(
    const char* label,
    const ImVec2& size = {0.0f, 0.0f},
    bool hasIcon = false,
    icons::IconKind icon = icons::IconKind::Aperture,
    bool disabled = false,
    const char* disabledReason = nullptr
);

bool SecondaryButton(
    const char* label,
    const ImVec2& size = {0.0f, 0.0f},
    bool active = false,
    bool hasIcon = false,
    icons::IconKind icon = icons::IconKind::Aperture,
    bool disabled = false,
    const char* disabledReason = nullptr,
    ActiveTone activeTone = ActiveTone::Accent
);

bool IconButtonCompact(
    const char* id,
    icons::IconKind icon,
    const ImVec2& size,
    bool active = false,
    bool disabled = false,
    const char* tooltip = nullptr,
    const char* disabledReason = nullptr,
    ActiveTone activeTone = ActiveTone::Accent
);

bool RailIconButton(
    const char* id,
    icons::IconKind icon,
    bool active,
    const char* tooltip,
    ActiveTone activeTone = ActiveTone::Accent
);

bool RailTargetButton(
    const char* id,
    const char* label,
    const char* tooltip
);

bool LabeledSliderFloat(
    const char* label,
    float* v,
    float vMin,
    float vMax,
    const char* format,
    ImGuiSliderFlags flags = 0,
    const char* resetLabel = nullptr,
    float resetValue = 0.0f
);

bool LabeledDragFloat(
    const char* label,
    float* v,
    float vSpeed,
    float vMin,
    float vMax,
    const char* format
);

bool LabeledDragFloat3(
    const char* label,
    float v[3],
    float vSpeed = 0.01f,
    float vMin = 0.0f,
    float vMax = 0.0f,
    const char* format = "%.2f"
);

bool LabeledCombo(
    const char* label,
    int* currentItem,
    const char* const items[],
    int itemsCount
);

bool BeginLabeledCombo(const char* label, const char* previewValue);
void EndLabeledCombo();

bool LabeledInputInt(
    const char* label,
    int* v,
    int step = 0,
    int stepFast = 0,
    const char* unitSuffix = nullptr
);

bool LabeledCheckbox(
    const char* label,
    bool* v,
    const char* hint = nullptr
);

bool ColorEdit3Linear(
    const char* label,
    glm::vec3* linearColor,
    ImGuiColorEditFlags flags = 0
);

bool LabeledInputText(
    const char* label,
    char* buf,
    std::size_t bufSize,
    const char* placeholder,
    bool hasError,
    const char* helperOrErrorText
);

int LightStatusStrip(
    const char* const names[3],
    const bool enabled[3],
    const float intensities[3],
    int selectedIndex
);

void ProgressBarAccent(float fraction, float width = 0.0f);

void StatusBar(const std::string& statusText);

} // namespace studio::widgets
