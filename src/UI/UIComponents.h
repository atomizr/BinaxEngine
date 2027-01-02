#pragma once

// BinaxUI data model.  Components are plain reflected values so the editor
// Inspector, the .bxcfg codec and the runtime all see exactly the same fields.
// A UI tree lives in its own entt registry (one per .bxcfg document); only a
// UIScreenRefComponent is stored in the scene.

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <functional>
#include <string>
#include <vector>

namespace Binax::UI
{

struct UIRectComponent
{
    glm::vec2 Position{0.0f, 0.0f};
    glm::vec2 Size{240.0f, 64.0f};
    glm::vec2 AnchorMin{0.5f, 0.5f};
    glm::vec2 AnchorMax{0.5f, 0.5f};
    glm::vec2 Pivot{0.5f, 0.5f};
    bool      Visible = true;
    bool      Interactable = true;
    int       ZOrder = 0;
};

struct UICanvasGroupComponent
{
    float Alpha = 1.0f;
    bool  BlocksRaycasts = true;
    bool  Interactable = true;
};

enum class UIAnimationPreset : int
{
    FadeIn = 0,
    FadeOut,
    PopIn,
    Pulse,
    SlideIn
};

struct UIAnimationComponent
{
    int   Preset = static_cast<int>(UIAnimationPreset::FadeIn);
    float Duration = 0.25f;
    // iam_ease_type from ImAnim.  Kept as an int in the serialized data model
    // so the components header stays independent from the renderer headers.
    int   Ease = 5; // iam_ease_out_cubic
    float ScaleFrom = 0.85f;
    glm::vec2 OffsetFrom{0.0f, 24.0f};
    float FadeFrom = 0.0f;
    bool  AutoPlay = false;
    bool  Loop = false;
};

struct UIButtonComponent
{
    std::string Text = "Button";
    std::string FontAsset;
    float FontSize = 24.0f;
    glm::vec4 TextColor{0.90f, 0.95f, 1.0f, 1.0f};
    glm::vec4 HoveredTextColor{1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 PressedTextColor{1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 DisabledTextColor{0.55f, 0.60f, 0.66f, 1.0f};

    glm::vec4 NormalColor{0.11f, 0.17f, 0.24f, 0.96f};
    glm::vec4 HoveredColor{0.16f, 0.27f, 0.38f, 1.0f};
    glm::vec4 PressedColor{0.12f, 0.36f, 0.56f, 1.0f};
    glm::vec4 DisabledColor{0.14f, 0.16f, 0.19f, 0.72f};
    glm::vec4 BorderColor{0.34f, 0.48f, 0.62f, 0.95f};

    std::string NormalTexture;
    std::string HoveredTexture;
    std::string PressedTexture;
    std::string DisabledTexture;

    float CornerRadius = 8.0f;
    float BorderWidth = 1.0f;

    // State-transition parameters.  Timing/easing comes from an optional
    // UIAnimationComponent on the same entity.
    float HoverScale = 1.03f;
    float PressedScale = 0.97f;
    glm::vec2 HoverOffset{0.0f, 0.0f};
    glm::vec2 PressedOffset{0.0f, 1.0f};
    float HoverAlpha = 1.0f;
    float PressedAlpha = 1.0f;

    // Lua callbacks.  Not reflected and never serialized.
    std::function<void()> OnClick;
};

struct UISliderComponent
{
    float Min = 0.0f;
    float Max = 1.0f;
    float Value = 0.5f;
    float Step = 0.0f;
    bool  Vertical = false;

    std::string TrackTexture;
    std::string FillTexture;
    std::string HandleTexture;
    glm::vec4 TrackColor{0.12f, 0.16f, 0.21f, 0.95f};
    glm::vec4 FillColor{0.22f, 0.63f, 0.92f, 1.0f};
    glm::vec4 HandleColor{0.88f, 0.94f, 1.0f, 1.0f};
    glm::vec4 BorderColor{0.30f, 0.39f, 0.48f, 0.95f};

    float TrackThickness = 8.0f;
    float HandleWidth = 20.0f;
    float HandleHeight = 28.0f;
    float CornerRadius = 5.0f;

    bool ShowValue = true;
    std::string FontAsset;
    float FontSize = 20.0f;
    glm::vec4 TextColor{0.88f, 0.93f, 0.98f, 1.0f};

    std::function<void(float)> OnValueChanged;
};

struct UIDropdownComponent
{
    std::vector<std::string> Items{"Option 1", "Option 2", "Option 3"};
    int SelectedIndex = 0;

    std::string FontAsset;
    float FontSize = 22.0f;
    glm::vec4 HeaderColor{0.11f, 0.17f, 0.24f, 0.96f};
    glm::vec4 HeaderHoverColor{0.16f, 0.27f, 0.38f, 1.0f};
    glm::vec4 HeaderPressedColor{0.12f, 0.36f, 0.56f, 1.0f};
    glm::vec4 ListColor{0.08f, 0.11f, 0.15f, 0.98f};
    glm::vec4 ItemHoverColor{0.16f, 0.31f, 0.44f, 1.0f};
    glm::vec4 TextColor{0.90f, 0.95f, 1.0f, 1.0f};
    glm::vec4 BorderColor{0.34f, 0.48f, 0.62f, 0.95f};

    std::string HeaderTexture;
    std::string ListTexture;
    float CornerRadius = 7.0f;
    float BorderWidth = 1.0f;
    float ItemHeight = 38.0f;
    float ListSpacing = 2.0f;

    std::function<void(int, const std::string&)> OnSelectionChanged;
};

struct UIImageComponent
{
    std::string TexturePath;
    glm::vec4 Tint{1.0f, 1.0f, 1.0f, 1.0f};
    // (u0, v0, u1, v1) in normalized texture space, top-left origin.
    glm::vec4 UVRect{0.0f, 0.0f, 1.0f, 1.0f};
    bool  PreserveAspect = false;
    float CornerRadius = 0.0f;
};

enum class UITextAlign : int
{
    Left = 0,
    Center,
    Right
};

enum class UIVerticalAlign : int
{
    Top = 0,
    Middle,
    Bottom
};

struct UITextComponent
{
    std::string Text = "Text";
    std::string FontAsset;
    float FontSize = 28.0f;
    glm::vec4 Color{0.92f, 0.96f, 1.0f, 1.0f};
    int HorizontalAlignment = static_cast<int>(UITextAlign::Left);
    int VerticalAlignment = static_cast<int>(UIVerticalAlign::Top);
    bool  WordWrap = false;

    bool  Shadow = false;
    glm::vec2 ShadowOffset{2.0f, 2.0f};
    glm::vec4 ShadowColor{0.0f, 0.0f, 0.0f, 0.65f};

    bool  Outline = false;
    float OutlineSize = 1.0f;
    glm::vec4 OutlineColor{0.0f, 0.0f, 0.0f, 1.0f};
};

// Stored in the level.  The actual UI tree is deliberately NOT part of the
// .bxlvl: this reference is the complete scene-side payload.
struct UIScreenRefComponent
{
    std::string ConfigPath = "Assets/UI/MainUI.bxcfg";
    bool Active = true;
    bool ActiveInPause = true;
    int  SortOrder = 0;
};

} // namespace Binax::UI
