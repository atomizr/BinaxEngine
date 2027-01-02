#include "UI/UISystem.h"

#include "ECS/Components/NameComponent.h"
#include "ECS/Components/ParentComponent.h"
#include "Reflect/ComponentRegistry.h"
#include "Reflect/EngineReflection.h"
#include "Renderer/Texture.h"
#include "Renderer/im_anim.h"
#include "Serialization/PropertySerializer.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_opengl3.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace Binax::UI
{

namespace
{
namespace fs = std::filesystem;

std::string LowerCopy(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string PathKey(const std::string& path)
{
    std::string key = path;
    std::replace(key.begin(), key.end(), '\\', '/');
    const fs::path p = Paths::FromUtf8(key);
    std::string ext = LowerCopy(Paths::ToUtf8(p.extension()));
    if (ext.empty())
        key += ".bxcfg";
    return key;
}

bool ValidEntity(const entt::registry& registry, entt::entity entity)
{
    return entity != entt::null && registry.valid(entity);
}

float Clamp01(float value)
{
    return std::clamp(value, 0.0f, 1.0f);
}

float EaseValue(int easeType, float t)
{
    t = Clamp01(t);
    return iam_eval_preset(std::clamp(easeType, 0, 24), t);
}

glm::vec2 ComputeRectPos(const UIDocument& doc, entt::entity entity,
                         glm::vec2 parentPos, glm::vec2 parentSize)
{
    const auto* rect = doc.Registry.try_get<UIRectComponent>(entity);
    if (!rect)
        return parentPos;
    const glm::vec2 anchorRef =
        parentPos + parentSize * (rect->AnchorMin +
                                  (rect->AnchorMax - rect->AnchorMin) * rect->Pivot);
    const glm::vec2 rawSize = parentSize * (rect->AnchorMax - rect->AnchorMin) + rect->Size;
    const glm::vec2 size(std::max(rawSize.x, 0.0f), std::max(rawSize.y, 0.0f));
    return anchorRef + rect->Position - size * rect->Pivot;
}

ImVec2 ToIm(glm::vec2 value) { return ImVec2(value.x, value.y); }

ImU32 ToU32(glm::vec4 color, float alpha)
{
    color.w *= alpha;
    color.r = Clamp01(color.r);
    color.g = Clamp01(color.g);
    color.b = Clamp01(color.b);
    color.w = Clamp01(color.w);
    return IM_COL32(static_cast<int>(color.r * 255.0f + 0.5f),
                    static_cast<int>(color.g * 255.0f + 0.5f),
                    static_cast<int>(color.b * 255.0f + 0.5f),
                    static_cast<int>(color.w * 255.0f + 0.5f));
}

glm::vec4 Mix(glm::vec4 a, glm::vec4 b, float t)
{
    return a + (b - a) * Clamp01(t);
}

float Lerp(float a, float b, float t)
{
    return a + (b - a) * Clamp01(t);
}

glm::vec4 ApplyAlpha(glm::vec4 color, float alpha)
{
    color.w *= alpha;
    return color;
}

std::string FormatValue(float value)
{
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    std::string out(buffer);
    while (out.size() > 3 && out.back() == '0')
        out.pop_back();
    if (!out.empty() && out.back() == '.')
        out.pop_back();
    return out;
}

std::string NormalizePresetName(const std::string& value)
{
    std::string out;
    for (unsigned char c : LowerCopy(value))
    {
        if (std::isalnum(c))
            out.push_back(static_cast<char>(c));
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// UISystem::Impl
// ---------------------------------------------------------------------------

struct UISystem::Impl
{
    std::unordered_map<std::string, std::unique_ptr<UIDocument>> Documents;
    std::unordered_map<std::string, std::unique_ptr<Texture>> Textures;
    std::unordered_map<std::string, ImFont*> Fonts;
    std::unordered_set<std::string> MissingFonts;
    std::vector<std::function<void()>> PendingCallbacks;
    std::vector<std::function<void()>> ExecutingCallbacks;
    bool FontsDirty = false;
    bool Paused = false;
};

namespace
{
// Text layout is shared by UIText, button labels and slider value labels.
struct TextLineLayout
{
    std::string Text;
    float Width = 0.0f;
};

std::vector<TextLineLayout> LayoutText(ImFont* font, float fontSize,
                                       const std::string& text, float wrapWidth,
                                       bool wordWrap)
{
    std::vector<TextLineLayout> lines;
    if (!font)
        return lines;
    auto addLine = [&](const char* begin, const char* end, float width)
    {
        TextLineLayout line;
        line.Text.assign(begin, end);
        line.Width = width;
        lines.push_back(std::move(line));
    };

    if (!wordWrap || wrapWidth <= 1.0f)
    {
        const char* begin = text.c_str();
        const char* end = begin + text.size();
        while (begin <= end)
        {
            const char* newline = static_cast<const char*>(std::memchr(begin, '\n', static_cast<size_t>(end - begin)));
            const char* lineEnd = newline ? newline : end;
            addLine(begin, lineEnd,
                    font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, begin, lineEnd).x);
            if (!newline)
                break;
            begin = newline + 1;
        }
        return lines;
    }

    const char* cursor = text.c_str();
    const char* end = cursor + text.size();
    while (cursor <= end)
    {
        const char* newline = static_cast<const char*>(std::memchr(cursor, '\n', static_cast<size_t>(end - cursor)));
        const char* segmentEnd = newline ? newline : end;
        const char* segmentStart = cursor;
        while (segmentStart < segmentEnd)
        {
            const float remaining = segmentEnd - segmentStart;
            const float width = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f,
                                                    segmentStart, segmentEnd).x;
            if (width <= wrapWidth || remaining <= 1.0f)
            {
                addLine(segmentStart, segmentEnd, width);
                segmentStart = segmentEnd;
                break;
            }
            const char* wrap = font->CalcWordWrapPositionA(
                fontSize / std::max(font->FontSize, 0.001f),
                segmentStart, segmentEnd, wrapWidth);
            if (wrap <= segmentStart)
                wrap = segmentStart + 1;
            addLine(segmentStart, wrap,
                    font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, segmentStart, wrap).x);
            segmentStart = wrap;
            while (segmentStart < segmentEnd && *segmentStart == ' ')
                ++segmentStart;
        }
        if (segmentStart == segmentEnd && (newline || segmentStart == cursor))
            addLine("", "", 0.0f);
        if (!newline)
            break;
        cursor = newline + 1;
        if (cursor == end)
            addLine("", "", 0.0f);
    }
    return lines;
}

void DrawTextBlock(ImDrawList* drawList, ImFont* font, float fontSize,
                   const std::string& text, ImVec2 rectMin, ImVec2 rectSize,
                   ImU32 color, int hAlign, int vAlign, bool wordWrap,
                   bool shadow, glm::vec2 shadowOffset, ImU32 shadowColor,
                   bool outline, float outlineSize, ImU32 outlineColor)
{
    if (!drawList || !font || text.empty() || fontSize <= 0.0f)
        return;
    const std::vector<TextLineLayout> lines = LayoutText(font, fontSize, text, rectSize.x, wordWrap);
    const float lineHeight = fontSize * 1.24f;
    const float totalHeight = lineHeight * static_cast<float>(lines.size());
    float y = rectMin.y;
    if (vAlign == static_cast<int>(UIVerticalAlign::Middle))
        y = rectMin.y + (rectSize.y - totalHeight) * 0.5f;
    else if (vAlign == static_cast<int>(UIVerticalAlign::Bottom))
        y = rectMin.y + rectSize.y - totalHeight;

    for (const TextLineLayout& line : lines)
    {
        float x = rectMin.x;
        if (hAlign == static_cast<int>(UITextAlign::Center))
            x = rectMin.x + (rectSize.x - line.Width) * 0.5f;
        else if (hAlign == static_cast<int>(UITextAlign::Right))
            x = rectMin.x + rectSize.x - line.Width;

        const char* begin = line.Text.c_str();
        const char* end = begin + line.Text.size();
        if (outline)
        {
            for (int oy = -1; oy <= 1; ++oy)
                for (int ox = -1; ox <= 1; ++ox)
                    if (ox != 0 || oy != 0)
                        drawList->AddText(font, fontSize,
                                          ImVec2(x + ox * outlineSize, y + oy * outlineSize),
                                          outlineColor, begin, end);
        }
        if (shadow)
            drawList->AddText(font, fontSize,
                              ImVec2(x + shadowOffset.x, y + shadowOffset.y),
                              shadowColor, begin, end);
        drawList->AddText(font, fontSize, ImVec2(x, y), color, begin, end);
        y += lineHeight;
    }
}

ImFont* GetFont(UISystem::Impl& impl, const std::string& asset, float fontSize)
{
    const int px = std::clamp(static_cast<int>(std::lround(fontSize)), 6, 512);
    std::string key = asset;
    if (!key.empty())
    {
        const std::string resolved = Paths::Resolve(key);
        key = resolved;
        const std::string cacheKey = key + "#" + std::to_string(px);
        if (auto found = impl.Fonts.find(cacheKey); found != impl.Fonts.end())
            return found->second;
        if (impl.MissingFonts.count(cacheKey))
            return ImGui::GetFont();
        ImGuiIO& io = ImGui::GetIO();
        if (io.Fonts)
        {
            ImFontConfig config;
            config.SizePixels = static_cast<float>(px);
            std::snprintf(config.Name, sizeof(config.Name), "BinaxUI %s %d", key.c_str(), px);
            ImFont* font = io.Fonts->AddFontFromFileTTF(
                key.c_str(), static_cast<float>(px), &config,
                io.Fonts->GetGlyphRangesCyrillic());
            if (font)
            {
                impl.Fonts.emplace(cacheKey, font);
                impl.FontsDirty = true;
                return font;
            }
        }
        impl.MissingFonts.insert(cacheKey);
        BINAX_LOG_WARN("BinaxUI: cannot load font '{}' at {} px; using the default font",
                       asset, px);
    }
    return ImGui::GetFont();
}

ImTextureID TextureId(UISystem::Impl& impl, const std::string& path)
{
    if (path.empty())
        return static_cast<ImTextureID>(nullptr);
    const std::string resolved = Paths::Resolve(path);
    if (auto found = impl.Textures.find(resolved); found != impl.Textures.end())
        return reinterpret_cast<ImTextureID>(static_cast<intptr_t>(found->second->GetID()));
    std::error_code ec;
    if (!fs::exists(Paths::FromUtf8(resolved), ec) || ec)
        return static_cast<ImTextureID>(nullptr);
    std::unique_ptr<Texture> texture = Texture::LoadFromFile(resolved, false);
    if (!texture)
        return static_cast<ImTextureID>(nullptr);
    const ImTextureID id = reinterpret_cast<ImTextureID>(static_cast<intptr_t>(texture->GetID()));
    impl.Textures.emplace(resolved, std::move(texture));
    return id;
}

void DrawStateRect(ImDrawList* drawList, UISystem::Impl& impl,
                   const std::string& texturePath, ImVec2 min, ImVec2 max,
                   ImU32 color, float rounding)
{
    if (max.x <= min.x || max.y <= min.y)
        return;
    const ImTextureID texture = TextureId(impl, texturePath);
    if (texture != static_cast<ImTextureID>(nullptr))
        drawList->AddImageRounded(texture, min, max, ImVec2(0, 1), ImVec2(1, 0),
                                  color, rounding, ImDrawFlags_RoundCornersAll);
    else
        drawList->AddRectFilled(min, max, color, rounding, ImDrawFlags_RoundCornersAll);
}

ImVec2 TransformPoint(ImVec2 p, ImVec2 origin, float scale)
{
    return ImVec2(origin.x + p.x * scale, origin.y + p.y * scale);
}

struct RenderPass
{
    UIDocument& Doc;
    UISystem::Impl& Impl;
    ImDrawList* DrawList = nullptr;
    ImVec2 ClipMin;
    ImVec2 ClipMax;
    ImVec2 Origin;
    float Scale = 1.0f;
    bool Interactive = false;
    glm::vec2 MouseCanvas{0.0f, 0.0f};
    bool MouseDown = false;
    bool Clicked = false;
    bool Released = false;
    bool PopupBlocksHover = false;

    struct DropdownOverlay
    {
        entt::entity Entity = entt::null;
        ImVec2 HeaderMin;
        ImVec2 HeaderMax;
        float DropT = 0.0f;
        ImVec2 PopupMin;
        ImVec2 PopupMax;
    };
    std::vector<DropdownOverlay> Dropdowns;
};

void PreloadFonts(UISystem::Impl& impl, UIDocument& doc, float canvasScale)
{
    const float scale = std::max(canvasScale, 0.01f);
    for (auto entity : doc.Registry.view<UIRectComponent>())
    {
        if (const auto* button = doc.Registry.try_get<UIButtonComponent>(entity))
            GetFont(impl, button->FontAsset, button->FontSize * scale);
        if (const auto* text = doc.Registry.try_get<UITextComponent>(entity))
            GetFont(impl, text->FontAsset, text->FontSize * scale);
        if (const auto* slider = doc.Registry.try_get<UISliderComponent>(entity))
            GetFont(impl, slider->FontAsset, slider->FontSize * scale);
        if (const auto* dropdown = doc.Registry.try_get<UIDropdownComponent>(entity))
            GetFont(impl, dropdown->FontAsset, dropdown->FontSize * scale);
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Singleton / document lifetime
// ---------------------------------------------------------------------------

UISystem& UISystem::Get()
{
    static UISystem instance;
    return instance;
}

UISystem::UISystem() : m_Impl(std::make_unique<Impl>()) {}
UISystem::~UISystem() = default;

std::string UISystem::NormalizePath(const std::string& path)
{
    std::string normalized = path;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    std::error_code ec;
    const fs::path given = Paths::FromUtf8(normalized);
    if (given.is_absolute() && Paths::HasProjectRoot())
    {
        const fs::path root = fs::weakly_canonical(Paths::GetProjectRoot(), ec);
        const fs::path absolute = fs::weakly_canonical(given, ec);
        if (!ec)
        {
            const fs::path rel = absolute.lexically_relative(root);
            const std::string relText = Paths::ToUtf8(rel);
            if (!rel.empty() && relText.rfind("..", 0) != 0)
                return relText;
        }
    }
    return PathKey(normalized);
}

bool UIElementHandle::Valid() const
{
    const UIDocument* doc = UISystem::Get().FindDocument(DocumentPath);
    return doc && Entity != entt::null && doc->Registry.valid(Entity) &&
           doc->Registry.any_of<UIRectComponent>(Entity);
}

UIDocument* UISystem::FindDocument(const std::string& path) const
{
    if (path.empty())
        return nullptr;
    const std::string key = NormalizePath(path);
    auto found = m_Impl->Documents.find(key);
    return found == m_Impl->Documents.end() ? nullptr : found->second.get();
}

UIDocument* UISystem::LoadDocument(const std::string& path, bool createIfMissing)
{
    const std::string key = NormalizePath(path);
    if (auto found = m_Impl->Documents.find(key); found != m_Impl->Documents.end())
        return found->second.get();

    Reflect::RegisterEngineComponents();
    const fs::path resolved = Paths::FromUtf8(Paths::Resolve(key));
    std::error_code ec;
    if (!fs::exists(resolved, ec) || ec)
    {
        if (!createIfMissing)
        {
            BINAX_LOG_WARN("BinaxUI: document '{}' was not found", key);
            return nullptr;
        }
        auto document = std::make_unique<UIDocument>();
        document->Path = key;
        const entt::entity canvas = document->Registry.create();
        document->Registry.emplace<NameComponent>(canvas, "Canvas");
        UIRectComponent root;
        root.Position = glm::vec2(0.0f);
        root.Size = glm::vec2(0.0f);
        root.AnchorMin = glm::vec2(0.0f);
        root.AnchorMax = glm::vec2(1.0f);
        root.Pivot = glm::vec2(0.0f);
        root.Visible = true;
        root.Interactable = true;
        root.ZOrder = 0;
        document->Registry.emplace<UIRectComponent>(canvas, root);
        document->Registry.emplace<UICanvasGroupComponent>(canvas);
        document->Dirty = true;
        UIDocument* raw = document.get();
        m_Impl->Documents.emplace(key, std::move(document));
        SaveDocument(key);
        return raw;
    }

    std::ifstream input(resolved, std::ios::binary);
    if (!input.is_open())
    {
        BINAX_LOG_ERROR("BinaxUI: cannot open '{}'", Paths::ToUtf8(resolved));
        return nullptr;
    }
    nlohmann::json root;
    try
    {
        input >> root;
    }
    catch (const std::exception& error)
    {
        BINAX_LOG_ERROR("BinaxUI: invalid .bxcfg '{}': {}", key, error.what());
        return nullptr;
    }
    if (!root.is_object() || !root.contains("elements") || !root["elements"].is_array())
    {
        BINAX_LOG_ERROR("BinaxUI: '{}' is not a BinaxUI document (missing elements array)", key);
        return nullptr;
    }

    auto document = std::make_unique<UIDocument>();
    document->Path = key;
    if (root.contains("canvas") && root["canvas"].is_object())
    {
        document->CanvasWidth = std::max(1, root["canvas"].value("width", 1920));
        document->CanvasHeight = std::max(1, root["canvas"].value("height", 1080));
    }

    std::unordered_map<int, entt::entity> byId;
    std::vector<std::pair<entt::entity, const nlohmann::json*>> created;
    auto& registry = document->Registry;
    for (const auto& element : root["elements"])
    {
        if (!element.is_object())
            continue;
        const entt::entity entity = registry.create();
        const int id = element.value("id", -1);
        if (id >= 0)
            byId[id] = entity;
        registry.emplace<NameComponent>(entity, element.value("name", std::string("Element")));
        if (element.contains("components") && element["components"].is_object())
            Serialization::PropertySerializer::DeserializeEntity(
                registry, entity, element["components"]);
        if (!registry.any_of<UIRectComponent>(entity))
            registry.emplace<UIRectComponent>(entity);
        if (!registry.any_of<NameComponent>(entity))
            registry.emplace<NameComponent>(entity, element.value("name", std::string("Element")));
        created.emplace_back(entity, &element);
    }
    for (const auto& [entity, element] : created)
    {
        if (element->contains("parent") && (*element)["parent"].is_number_integer())
        {
            const auto parentIt = byId.find((*element)["parent"].get<int>());
            if (parentIt != byId.end() && parentIt->second != entity)
                registry.emplace_or_replace<ParentComponent>(entity, parentIt->second);
            else
                registry.remove<ParentComponent>(entity);
        }
    }
    document->Dirty = false;
    document->LayoutDirty = true;
    UIDocument* raw = document.get();
    m_Impl->Documents.emplace(key, std::move(document));
    return raw;
}

void UISystem::UnloadDocument(const std::string& path)
{
    const std::string key = NormalizePath(path);
    auto found = m_Impl->Documents.find(key);
    if (found == m_Impl->Documents.end())
        return;
    if (found->second->EditorPinned)
    {
        found->second->Active = false;
        return;
    }
    m_Impl->Documents.erase(found);
}

void UISystem::Clear()
{
    m_Impl->PendingCallbacks.clear();
    m_Impl->ExecutingCallbacks.clear();
    m_Impl->Documents.clear();
    m_Impl->Textures.clear();
    m_Impl->Fonts.clear();
    m_Impl->MissingFonts.clear();
}

void UISystem::SetEditorPinned(const std::string& path, bool pinned)
{
    if (UIDocument* doc = FindDocument(path))
        doc->EditorPinned = pinned;
}

bool UISystem::SaveDocument(const std::string& path)
{
    UIDocument* doc = FindDocument(path);
    if (!doc)
        return false;

    Reflect::RegisterEngineComponents();
    nlohmann::json root;
    root["version"] = 1;
    root["type"] = "BinaxUI";
    root["canvas"] = {{"width", doc->CanvasWidth}, {"height", doc->CanvasHeight},
                      {"scaleMode", "Fit"}};
    root["elements"] = nlohmann::json::array();

    std::vector<entt::entity> entities;
    for (auto entity : doc->Registry.view<UIRectComponent>())
        entities.push_back(entity);
    std::sort(entities.begin(), entities.end());
    std::unordered_map<entt::entity, int> idOf;
    for (size_t i = 0; i < entities.size(); ++i)
        idOf[entities[i]] = static_cast<int>(i + 1);
    for (entt::entity entity : entities)
    {
        const std::string name = ElementName(*doc, entity);
        if (!doc->Registry.any_of<NameComponent>(entity))
            doc->Registry.emplace<NameComponent>(entity, name);
        nlohmann::json element;
        element["id"] = idOf[entity];
        element["name"] = name;
        if (const auto* parent = doc->Registry.try_get<ParentComponent>(entity);
            parent && parent->Parent != entt::null && idOf.count(parent->Parent))
            element["parent"] = idOf[parent->Parent];
        element["components"] = Serialization::PropertySerializer::SerializeEntity(
            doc->Registry, entity);
        root["elements"].push_back(std::move(element));
    }

    const fs::path resolved = Paths::FromUtf8(Paths::Resolve(doc->Path));
    std::error_code ec;
    fs::create_directories(resolved.parent_path(), ec);
    std::ofstream output(resolved, std::ios::binary | std::ios::trunc);
    if (!output.is_open())
    {
        BINAX_LOG_ERROR("BinaxUI: cannot save '{}'", Paths::ToUtf8(resolved));
        return false;
    }
    output << root.dump(2);
    output.flush();
    const bool ok = output.good();
    if (ok)
        doc->Dirty = false;
    return ok;
}

int UISystem::SaveAllDirty()
{
    int saved = 0;
    for (auto& [key, document] : m_Impl->Documents)
    {
        if (document->Dirty && SaveDocument(key))
            ++saved;
    }
    return saved;
}

void UISystem::MarkDirty(const std::string& path, bool dirty)
{
    if (UIDocument* doc = FindDocument(path))
    {
        doc->Dirty = dirty;
        doc->LayoutDirty = true;
    }
}

std::vector<std::string> UISystem::AllDocumentPaths() const
{
    std::vector<std::string> paths;
    paths.reserve(m_Impl->Documents.size());
    for (const auto& [key, _] : m_Impl->Documents)
        paths.push_back(key);
    std::sort(paths.begin(), paths.end());
    return paths;
}

std::vector<std::string> UISystem::ActiveDocumentPaths() const
{
    std::vector<const UIDocument*> active;
    for (const auto& [key, document] : m_Impl->Documents)
        if (document->Active)
            active.push_back(document.get());
    std::stable_sort(active.begin(), active.end(),
                     [](const UIDocument* a, const UIDocument* b)
                     {
                         if (a->SortOrder != b->SortOrder)
                             return a->SortOrder < b->SortOrder;
                         return a->Path < b->Path;
                     });
    std::vector<std::string> paths;
    paths.reserve(active.size());
    for (const UIDocument* document : active)
        paths.push_back(document->Path);
    return paths;
}

void UISystem::SyncScene(entt::registry& sceneRegistry)
{
    for (auto& [key, document] : m_Impl->Documents)
        document->Active = false;
    auto view = sceneRegistry.view<UIScreenRefComponent>();
    for (entt::entity entity : view)
    {
        const auto& ref = view.get<UIScreenRefComponent>(entity);
        if (ref.ConfigPath.empty())
            continue;
        UIDocument* doc = LoadDocument(ref.ConfigPath, false);
        if (!doc)
        {
            BINAX_LOG_WARN("BinaxUI: scene UI screen '{}' is missing", ref.ConfigPath);
            continue;
        }
        doc->Active = ref.Active;
        doc->ActiveInPause = ref.ActiveInPause;
        doc->SortOrder = ref.SortOrder;
        doc->LayoutDirty = true;
        BINAX_LOG_INFO("BinaxUI: scene screen '{}' active={} activeInPause={} sort={}",
                       doc->Path, doc->Active, doc->ActiveInPause, doc->SortOrder);
    }
}

std::string UISystem::MakeDefaultPath(entt::registry& sceneRegistry)
{
    (void)sceneRegistry;
    for (int index = 1; index < 10000; ++index)
    {
        const std::string candidate =
            index == 1 ? std::string("Assets/UI/MainUI.bxcfg")
                       : "Assets/UI/MainUI" + std::to_string(index) + ".bxcfg";
        std::error_code ec;
        if (!fs::exists(Paths::FromUtf8(Paths::Resolve(candidate)), ec))
            return candidate;
    }
    return "Assets/UI/MainUI.bxcfg";
}

// ---------------------------------------------------------------------------
// Element helpers
// ---------------------------------------------------------------------------

std::string UISystem::ElementName(const UIDocument& doc, entt::entity entity) const
{
    if (ValidEntity(doc.Registry, entity))
    {
        if (const auto* name = doc.Registry.try_get<NameComponent>(entity))
            return name->Name;
    }
    return "Element";
}

std::string UISystem::ElementPath(const UIDocument& doc, entt::entity entity) const
{
    std::vector<std::string> parts;
    std::unordered_set<entt::entity> guard;
    entt::entity current = entity;
    while (ValidEntity(doc.Registry, current) && guard.insert(current).second)
    {
        parts.push_back(ElementName(doc, current));
        const auto* parent = doc.Registry.try_get<ParentComponent>(current);
        if (!parent || !ValidEntity(doc.Registry, parent->Parent))
            break;
        current = parent->Parent;
    }
    std::reverse(parts.begin(), parts.end());
    std::string result;
    for (const std::string& part : parts)
    {
        if (!result.empty())
            result.push_back('/');
        result += part;
    }
    return result;
}

std::string UISystem::UniqueElementName(const UIDocument& doc,
                                        const std::string& base) const
{
    std::unordered_set<std::string> names;
    for (auto entity : doc.Registry.view<NameComponent>())
        names.insert(doc.Registry.get<NameComponent>(entity).Name);
    if (!names.count(base))
        return base;
    for (int suffix = 2; suffix < 100000; ++suffix)
    {
        const std::string candidate = base + " " + std::to_string(suffix);
        if (!names.count(candidate))
            return candidate;
    }
    return base;
}

UIElementHandle UISystem::FindInDocument(const std::string& path,
                                         const std::string& nameOrPath) const
{
    UIDocument* doc = FindDocument(path);
    if (!doc || nameOrPath.empty())
        return {};
    auto view = doc->Registry.view<UIRectComponent>();
    for (entt::entity entity : view)
    {
        const std::string name = ElementName(*doc, entity);
        if (name == nameOrPath || ElementPath(*doc, entity) == nameOrPath)
            return UIElementHandle{doc->Path, entity};
    }
    return {};
}

UIElementHandle UISystem::Find(const std::string& nameOrPath) const
{
    std::vector<std::string> paths = ActiveDocumentPaths();
    std::stable_sort(paths.begin(), paths.end(),
                     [this](const std::string& a, const std::string& b)
                     {
                         const UIDocument* da = FindDocument(a);
                         const UIDocument* db = FindDocument(b);
                         if (!da || !db)
                             return a < b;
                         if (da->SortOrder != db->SortOrder)
                             return da->SortOrder > db->SortOrder;
                         return a < b;
                     });
    for (const std::string& path : paths)
    {
        UIElementHandle handle = FindInDocument(path, nameOrPath);
        if (handle.Valid())
            return handle;
    }
    return {};
}

entt::entity UISystem::AddElement(UIDocument& doc, const std::string& typeName,
                                  entt::entity parent, const std::string& name)
{
    if (ValidEntity(doc.Registry, parent) &&
        !doc.Registry.any_of<UIRectComponent>(parent))
        parent = entt::null;

    const std::string type = LowerCopy(typeName);
    if ((type == "canvas" || type == "screen"))
        parent = entt::null;

    entt::entity entity = doc.Registry.create();
    const std::string uniqueName = UniqueElementName(doc, name.empty() ? typeName : name);
    doc.Registry.emplace<NameComponent>(entity, uniqueName);
    UIRectComponent rect;
    rect.Position = glm::vec2(0.0f);
    rect.Size = glm::vec2(240.0f, 64.0f);
    rect.AnchorMin = glm::vec2(0.5f);
    rect.AnchorMax = glm::vec2(0.5f);
    rect.Pivot = glm::vec2(0.5f);

    if (type == "canvas" || type == "screen")
    {
        rect.Size = glm::vec2(0.0f);
        rect.AnchorMin = glm::vec2(0.0f);
        rect.AnchorMax = glm::vec2(1.0f);
        rect.Pivot = glm::vec2(0.0f);
    }
    else if (type == "group")
    {
        rect.Size = glm::vec2(420.0f, 300.0f);
    }
    else if (type == "button")
    {
        rect.Size = glm::vec2(260.0f, 66.0f);
    }
    else if (type == "slider")
    {
        rect.Size = glm::vec2(360.0f, 54.0f);
    }
    else if (type == "dropdown")
    {
        rect.Size = glm::vec2(340.0f, 54.0f);
    }
    else if (type == "image")
    {
        rect.Size = glm::vec2(256.0f, 256.0f);
    }
    else if (type == "text")
    {
        rect.Size = glm::vec2(420.0f, 56.0f);
    }
    doc.Registry.emplace<UIRectComponent>(entity, rect);

    if (type == "canvas" || type == "group")
        doc.Registry.emplace<UICanvasGroupComponent>(entity);

    if (type == "button")
    {
        doc.Registry.emplace<UIButtonComponent>(entity);
        EnsureAnimationComponent(doc, entity);
        doc.Registry.get<UIAnimationComponent>(entity).Duration = 0.14f;
    }
    else if (type == "dropdown")
    {
        doc.Registry.emplace<UIDropdownComponent>(entity);
        EnsureAnimationComponent(doc, entity);
        doc.Registry.get<UIAnimationComponent>(entity).Duration = 0.18f;
    }
    else if (type == "slider")
    {
        doc.Registry.emplace<UISliderComponent>(entity);
    }
    else if (type == "image")
    {
        doc.Registry.emplace<UIImageComponent>(entity);
    }
    else if (type == "text")
    {
        doc.Registry.emplace<UITextComponent>(entity);
        doc.Registry.get<UITextComponent>(entity).Text = uniqueName;
    }
    else
    {
        rect.Size = glm::vec2(420.0f, 300.0f);
        doc.Registry.get<UIRectComponent>(entity) = rect;
    }

    if (ValidEntity(doc.Registry, parent) && parent != entity)
        doc.Registry.emplace<ParentComponent>(entity, parent);

    doc.Dirty = true;
    doc.LayoutDirty = true;
    return entity;
}

bool UISystem::RemoveElement(UIDocument& doc, entt::entity entity)
{
    if (!ValidEntity(doc.Registry, entity))
        return false;
    std::unordered_set<entt::entity> dead;
    std::vector<entt::entity> stack{entity};
    while (!stack.empty())
    {
        const entt::entity current = stack.back();
        stack.pop_back();
        if (!ValidEntity(doc.Registry, current) || !dead.insert(current).second)
            continue;
        auto view = doc.Registry.view<ParentComponent>();
        for (entt::entity child : view)
            if (view.get<ParentComponent>(child).Parent == current)
                stack.push_back(child);
    }
    for (auto& [key, state] : doc.Animations)
        if (dead.count(key))
            state.Playing = false;
    for (auto& [key, state] : doc.Widgets)
        if (dead.count(key))
            state.DraggingSlider = false;
    for (entt::entity e : dead)
        if (doc.Registry.valid(e))
            doc.Registry.destroy(e);
    doc.Dirty = true;
    doc.LayoutDirty = true;
    return true;
}

bool UISystem::ReparentElement(UIDocument& doc, entt::entity child, entt::entity parent)
{
    if (!ValidEntity(doc.Registry, child) || child == parent)
        return false;
    if (ValidEntity(doc.Registry, parent))
    {
        for (entt::entity current = parent; ValidEntity(doc.Registry, current);)
        {
            if (current == child)
                return false;
            const auto* pc = doc.Registry.try_get<ParentComponent>(current);
            if (!pc)
                break;
            current = pc->Parent;
        }
        doc.Registry.emplace_or_replace<ParentComponent>(child, parent);
    }
    else
    {
        doc.Registry.remove<ParentComponent>(child);
    }
    doc.Dirty = true;
    doc.LayoutDirty = true;
    return true;
}

void UISystem::EnsureAnimationComponent(UIDocument& doc, entt::entity entity)
{
    if (ValidEntity(doc.Registry, entity) &&
        !doc.Registry.any_of<UIAnimationComponent>(entity))
        doc.Registry.emplace<UIAnimationComponent>(entity);
}

// ---------------------------------------------------------------------------
// Layout / hit testing
// ---------------------------------------------------------------------------

void UISystem::RebuildLayout(UIDocument& doc)
{
    doc.Layout.clear();
    doc.DrawOrder.clear();
    std::unordered_map<entt::entity, std::vector<entt::entity>> children;
    std::vector<entt::entity> roots;
    for (auto entity : doc.Registry.view<UIRectComponent>())
    {
        const auto* parent = doc.Registry.try_get<ParentComponent>(entity);
        if (parent && parent->Parent != entt::null &&
            parent->Parent != entity && doc.Registry.valid(parent->Parent) &&
            doc.Registry.any_of<UIRectComponent>(parent->Parent))
            children[parent->Parent].push_back(entity);
        else
            roots.push_back(entity);
    }
    auto sortChildren = [&](std::vector<entt::entity>& list)
    {
        std::sort(list.begin(), list.end(), [&](entt::entity a, entt::entity b)
        {
            const int za = doc.Registry.get<UIRectComponent>(a).ZOrder;
            const int zb = doc.Registry.get<UIRectComponent>(b).ZOrder;
            if (za != zb)
                return za < zb;
            return static_cast<uint32_t>(a) < static_cast<uint32_t>(b);
        });
    };
    sortChildren(roots);
    for (auto& [_, list] : children)
        sortChildren(list);

    std::vector<entt::entity> path;
    std::unordered_set<entt::entity> visited;
    std::function<void(entt::entity, glm::vec2, glm::vec2, float, bool, bool)> visit =
        [&](entt::entity entity, glm::vec2 parentPos, glm::vec2 parentSize,
            float parentAlpha, bool parentVisible, bool parentInteractable)
    {
        if (!doc.Registry.valid(entity) || visited.count(entity))
            return;
        visited.insert(entity);
        const UIRectComponent& rect = doc.Registry.get<UIRectComponent>(entity);
        UILayout layout;
        layout.Pos = ComputeRectPos(doc, entity, parentPos, parentSize);
        const glm::vec2 rawSize =
            parentSize * (rect.AnchorMax - rect.AnchorMin) + rect.Size;
        layout.Size = glm::vec2(std::max(rawSize.x, 0.0f), std::max(rawSize.y, 0.0f));
        const auto* group = doc.Registry.try_get<UICanvasGroupComponent>(entity);
        float groupAlpha = group ? group->Alpha : 1.0f;
        float animAlpha = 1.0f;
        if (!doc.EditorNeutral)
        if (const auto it = doc.Animations.find(entity); it != doc.Animations.end())
        {
            if (it->second.UsesGroupAlpha && group)
                groupAlpha = it->second.Alpha;
            else
                animAlpha = it->second.Alpha;
        }
        layout.EffectiveAlpha = parentAlpha * groupAlpha * animAlpha;
        layout.Visible = rect.Visible && parentVisible;
        layout.Interactable = rect.Interactable && parentInteractable &&
                              (!group || (group->Interactable && group->BlocksRaycasts));
        doc.Layout[entity] = layout;
        doc.DrawOrder.push_back(entity);

        const auto it = children.find(entity);
        if (it != children.end())
            for (entt::entity child : it->second)
                visit(child, layout.Pos, layout.Size, layout.EffectiveAlpha,
                      layout.Visible, layout.Interactable);
    };

    for (entt::entity root : roots)
        visit(root, glm::vec2(0.0f), glm::vec2(doc.CanvasWidth, doc.CanvasHeight),
              1.0f, true, true);
    doc.LayoutDirty = false;
}

const UILayout* UISystem::GetLayout(const UIDocument& doc, entt::entity entity) const
{
    const auto it = doc.Layout.find(entity);
    return it == doc.Layout.end() ? nullptr : &it->second;
}

entt::entity UISystem::HitTest(const UIDocument& doc, glm::vec2 point,
                               bool requireInteractable) const
{
    for (auto it = doc.DrawOrder.rbegin(); it != doc.DrawOrder.rend(); ++it)
    {
        const auto layoutIt = doc.Layout.find(*it);
        if (layoutIt == doc.Layout.end())
            continue;
        const UILayout& layout = layoutIt->second;
        if (!layout.Visible || layout.EffectiveAlpha <= 0.001f)
            continue;
        if (requireInteractable && !layout.Interactable)
            continue;
        if (point.x >= layout.Pos.x && point.y >= layout.Pos.y &&
            point.x <= layout.Pos.x + layout.Size.x &&
            point.y <= layout.Pos.y + layout.Size.y)
            return *it;
    }
    return entt::null;
}

glm::vec2 UISystem::ComputePositionForRect(const UIDocument& doc, entt::entity entity,
                                           glm::vec2 newTopLeft)
{
    const auto* rect = doc.Registry.try_get<UIRectComponent>(entity);
    if (!rect)
        return newTopLeft;
    glm::vec2 parentPos(0.0f);
    glm::vec2 parentSize(doc.CanvasWidth, doc.CanvasHeight);
    if (const auto* parent = doc.Registry.try_get<ParentComponent>(entity);
        parent && parent->Parent != entt::null)
    {
        const auto parentLayout = doc.Layout.find(parent->Parent);
        if (parentLayout != doc.Layout.end())
        {
            parentPos = parentLayout->second.Pos;
            parentSize = parentLayout->second.Size;
        }
    }
    const glm::vec2 anchorRef =
        parentPos + parentSize * (rect->AnchorMin +
                                  (rect->AnchorMax - rect->AnchorMin) * rect->Pivot);
    const glm::vec2 newSize =
        parentSize * (rect->AnchorMax - rect->AnchorMin) + rect->Size;
    return newTopLeft - anchorRef + glm::vec2(std::max(newSize.x, 0.0f),
                                               std::max(newSize.y, 0.0f)) * rect->Pivot;
}

// ---------------------------------------------------------------------------
// Animation
// ---------------------------------------------------------------------------

void UISystem::UpdateAnimations(UIDocument& doc, float delta)
{
    if (doc.EditorNeutral)
        return;
    for (auto entity : doc.Registry.view<UIAnimationComponent>())
    {
        UIAnimationComponent& animation = doc.Registry.get<UIAnimationComponent>(entity);
        UIAnimationState& state = doc.Animations[entity];
        if (!state.Initialized)
        {
            state.Initialized = true;
            state.Alpha = 1.0f;
            state.Scale = 1.0f;
            state.Offset = glm::vec2(0.0f);
            state.UsesGroupAlpha = doc.Registry.any_of<UICanvasGroupComponent>(entity);
            if (animation.AutoPlay)
                PlayAnimation(doc, entity, animation.Preset, -1.0f);
        }
        if (!state.Playing)
            continue;
        state.Time += std::max(delta, 0.0f);
        float t = state.Duration > 1e-6f ? state.Time / state.Duration : 1.0f;
        if (state.Loop && state.Duration > 1e-6f)
            t = std::fmod(t, 1.0f);
        const float eased = EaseValue(state.Ease, Clamp01(t));
        state.Alpha = Lerp(state.AlphaFrom, state.AlphaTo, eased);
        state.Scale = Lerp(state.ScaleFrom, state.ScaleTo, eased);
        state.Offset = state.OffsetFrom + (state.OffsetTo - state.OffsetFrom) * eased;
        if (!state.Loop && state.Time >= state.Duration)
        {
            state.Time = state.Duration;
            state.Alpha = state.AlphaTo;
            state.Scale = state.ScaleTo;
            state.Offset = state.OffsetTo;
            state.Playing = false;
        }
    }
    doc.LayoutDirty = true;
}

void UISystem::PlayAnimation(UIDocument& doc, entt::entity entity,
                             int preset, float durationOverride)
{
    if (!ValidEntity(doc.Registry, entity))
        return;
    const UIAnimationComponent* animation = doc.Registry.try_get<UIAnimationComponent>(entity);
    if (!animation)
        return;
    UIAnimationState& state = doc.Animations[entity];
    const bool hadState = state.Initialized;
    if (!state.Initialized)
    {
        state.Initialized = true;
        state.Alpha = 1.0f;
        state.Scale = 1.0f;
    }
    const bool hasGroup = doc.Registry.any_of<UICanvasGroupComponent>(entity);
    state.UsesGroupAlpha = hasGroup;
    const auto* group = doc.Registry.try_get<UICanvasGroupComponent>(entity);
    const float baseAlpha = hasGroup && group ? Clamp01(group->Alpha) : 1.0f;
    state.Duration = std::max(0.01f, durationOverride >= 0.0f ? durationOverride
                                                              : animation->Duration);
    state.Ease = animation->Ease;
    state.Loop = animation->Loop;
    state.Time = 0.0f;
    state.Playing = true;
    state.AlphaFrom = hadState ? state.Alpha : baseAlpha;
    state.AlphaTo = baseAlpha;
    state.ScaleFrom = 1.0f;
    state.ScaleTo = 1.0f;
    state.OffsetFrom = glm::vec2(0.0f);
    state.OffsetTo = glm::vec2(0.0f);

    switch (static_cast<UIAnimationPreset>(preset))
    {
    case UIAnimationPreset::FadeOut:
        state.AlphaTo = 0.0f;
        break;
    case UIAnimationPreset::PopIn:
        state.AlphaFrom = animation->FadeFrom;
        state.ScaleFrom = animation->ScaleFrom;
        break;
    case UIAnimationPreset::Pulse:
        state.AlphaFrom = baseAlpha * 0.55f;
        state.ScaleFrom = 1.0f;
        state.AlphaTo = baseAlpha;
        state.ScaleTo = 1.0f;
        break;
    case UIAnimationPreset::SlideIn:
        state.AlphaFrom = animation->FadeFrom;
        state.OffsetFrom = animation->OffsetFrom;
        break;
    case UIAnimationPreset::FadeIn:
    default:
        state.AlphaFrom = 0.0f;
        break;
    }
    doc.LayoutDirty = true;
}

bool UISystem::PlayAnimationByName(UIDocument& doc, entt::entity entity,
                                   const std::string& presetOrName,
                                   float durationOverride)
{
    const std::string name = NormalizePresetName(presetOrName);
    int preset = static_cast<int>(UIAnimationPreset::FadeIn);
    if (name == "fadein" || name == "fade")
        preset = static_cast<int>(UIAnimationPreset::FadeIn);
    else if (name == "fadeout")
        preset = static_cast<int>(UIAnimationPreset::FadeOut);
    else if (name == "popin" || name == "pop")
        preset = static_cast<int>(UIAnimationPreset::PopIn);
    else if (name == "pulse")
        preset = static_cast<int>(UIAnimationPreset::Pulse);
    else if (name == "slidein" || name == "slide")
        preset = static_cast<int>(UIAnimationPreset::SlideIn);
    else
        return false;
    if (!doc.Registry.any_of<UIAnimationComponent>(entity))
        doc.Registry.emplace<UIAnimationComponent>(entity);
    PlayAnimation(doc, entity, preset, durationOverride);
    return true;
}

// ---------------------------------------------------------------------------
// Drawing and interaction (continued below)
// ---------------------------------------------------------------------------

namespace
{
struct VisualTransform
{
    glm::vec2 Offset{0.0f, 0.0f};
    float Scale = 1.0f;
};

struct ScreenQuad
{
    ImVec2 Min;
    ImVec2 Max;
    ImVec2 Size() const { return ImVec2(Max.x - Min.x, Max.y - Min.y); }
    bool Contains(glm::vec2 point) const
    {
        return point.x >= Min.x && point.y >= Min.y &&
               point.x <= Max.x && point.y <= Max.y;
    }
};

float baseScale(RenderPass& pass)
{
    return pass.Scale;
}

VisualTransform BaseVisualTransform(RenderPass& pass, entt::entity entity)
{
    VisualTransform transform;
    if (pass.Doc.EditorNeutral)
        return transform;
    if (const auto it = pass.Doc.Animations.find(entity); it != pass.Doc.Animations.end())
    {
        transform.Offset = it->second.Offset;
        transform.Scale = it->second.Scale;
    }
    return transform;
}

VisualTransform ButtonVisualTransform(RenderPass& pass, entt::entity entity)
{
    VisualTransform transform = BaseVisualTransform(pass, entity);
    if (pass.Doc.EditorNeutral)
        return transform;
    const auto* button = pass.Doc.Registry.try_get<UIButtonComponent>(entity);
    if (!button)
        return transform;
    const UIWidgetState& state = pass.Doc.Widgets[entity];
    const float hover = state.Hover;
    const float press = state.Press;
    transform.Offset += button->HoverOffset * hover + button->PressedOffset * press;
    transform.Scale *= 1.0f + (button->HoverScale - 1.0f) * hover +
                       (button->PressedScale - 1.0f) * press;
    return transform;
}

ScreenQuad MakeQuad(RenderPass& pass, entt::entity entity, const UILayout& layout,
                    glm::vec2 localPos, glm::vec2 localSize,
                    const VisualTransform& transform)
{
    const UIRectComponent& rect = pass.Doc.Registry.get<UIRectComponent>(entity);
    const glm::vec2 pivot = layout.Pos + layout.Size * rect.Pivot;
    const glm::vec2 worldPos =
        pivot + transform.Offset + (localPos - pivot) * transform.Scale;
    const glm::vec2 worldSize = localSize * transform.Scale;
    const ImVec2 min = TransformPoint(ToIm(worldPos), pass.Origin, pass.Scale);
    return ScreenQuad{min, ImVec2(min.x + worldSize.x * pass.Scale,
                                  min.y + worldSize.y * pass.Scale)};
}

ScreenQuad ElementQuad(RenderPass& pass, entt::entity entity, const UILayout& layout,
                       const VisualTransform& transform)
{
    return MakeQuad(pass, entity, layout, layout.Pos, layout.Size, transform);
}

void DrawButton(RenderPass& pass, entt::entity entity)
{
    const UILayout& layout = pass.Doc.Layout.at(entity);
    const UIButtonComponent& button = pass.Doc.Registry.get<UIButtonComponent>(entity);
    const UIWidgetState& state = pass.Doc.Widgets[entity];
    const VisualTransform transform = ButtonVisualTransform(pass, entity);
    const ScreenQuad quad = ElementQuad(pass, entity, layout, transform);
    if (quad.Max.x <= quad.Min.x || quad.Max.y <= quad.Min.y)
        return;

    const bool disabled = !layout.Interactable;
    const float hover = (disabled || pass.Doc.EditorNeutral) ? 0.0f : state.Hover;
    const float press = (disabled || pass.Doc.EditorNeutral) ? 0.0f : state.Press;
    glm::vec4 fill = Mix(button.NormalColor, button.HoveredColor, hover);
    fill = Mix(fill, button.PressedColor, press);
    glm::vec4 textColor = Mix(button.TextColor, button.HoveredTextColor, hover);
    textColor = Mix(textColor, button.PressedTextColor, press);
    std::string texture = button.NormalTexture;
    if (disabled)
    {
        fill = button.DisabledColor;
        textColor = button.DisabledTextColor;
        texture = button.DisabledTexture;
    }
    else if (press > 0.5f && !button.PressedTexture.empty())
        texture = button.PressedTexture;
    else if (hover > 0.5f && !button.HoveredTexture.empty())
        texture = button.HoveredTexture;

    const float alphaMul = disabled ? 1.0f
                           : Lerp(Lerp(1.0f, button.HoverAlpha, hover),
                                  button.PressedAlpha, press);
    const float alpha = layout.EffectiveAlpha * alphaMul;
    const float rounding = std::max(button.CornerRadius * transform.Scale * pass.Scale, 0.0f);
    DrawStateRect(pass.DrawList, pass.Impl, texture, quad.Min, quad.Max,
                  ToU32(fill, alpha), rounding);
    if (button.BorderWidth > 0.0f)
        pass.DrawList->AddRect(quad.Min, quad.Max, ToU32(button.BorderColor, alpha),
                               rounding, ImDrawFlags_RoundCornersAll,
                               std::max(button.BorderWidth * pass.Scale, 0.5f));

    const float fontPx = button.FontSize * pass.Scale;
    ImFont* font = GetFont(pass.Impl, button.FontAsset, fontPx);
    DrawTextBlock(pass.DrawList, font, fontPx * transform.Scale, button.Text,
                  quad.Min, quad.Size(), ToU32(textColor, alpha),
                  static_cast<int>(UITextAlign::Center),
                  static_cast<int>(UIVerticalAlign::Middle), false,
                  false, glm::vec2(0.0f), ToU32(glm::vec4(0.0f), alpha),
                  false, 0.0f, ToU32(glm::vec4(0.0f), alpha));
}

void DrawSlider(RenderPass& pass, entt::entity entity)
{
    const UILayout& layout = pass.Doc.Layout.at(entity);
    const UISliderComponent& slider = pass.Doc.Registry.get<UISliderComponent>(entity);
    const VisualTransform transform = BaseVisualTransform(pass, entity);
    const float alpha = layout.EffectiveAlpha;
    const float range = slider.Max - slider.Min;
    const float ratio = std::abs(range) > 1e-8f
                            ? Clamp01((slider.Value - slider.Min) / range) : 0.0f;
    const float rounding = slider.CornerRadius * baseScale(pass);
    const float thickness = std::max(slider.TrackThickness, 1.0f);
    const glm::vec2 handleSize(std::max(slider.HandleWidth, 2.0f),
                               std::max(slider.HandleHeight, 2.0f));

    auto virtualHandleCenter = [&]() -> glm::vec2
    {
        if (slider.Vertical)
        {
            const float travel = std::max(layout.Size.y - handleSize.y, 0.0f);
            return glm::vec2(layout.Pos.x + layout.Size.x * 0.5f,
                             layout.Pos.y + layout.Size.y - handleSize.y * 0.5f -
                                 ratio * travel);
        }
        const float travel = std::max(layout.Size.x - handleSize.x, 0.0f);
        return glm::vec2(layout.Pos.x + handleSize.x * 0.5f + ratio * travel,
                         layout.Pos.y + layout.Size.y * 0.5f);
    };
    const glm::vec2 handleCenter = virtualHandleCenter();

    if (slider.Vertical)
    {
        const glm::vec2 trackPos(layout.Pos.x + (layout.Size.x - thickness) * 0.5f,
                                 layout.Pos.y);
        const ScreenQuad track = MakeQuad(pass, entity, layout, trackPos,
                                          glm::vec2(thickness, layout.Size.y), transform);
        DrawStateRect(pass.DrawList, pass.Impl, slider.TrackTexture, track.Min, track.Max,
                      ToU32(slider.TrackColor, alpha), rounding);
        const float fillTop = handleCenter.y;
        const ScreenQuad fill = MakeQuad(pass, entity, layout,
                                         glm::vec2(trackPos.x, fillTop),
                                         glm::vec2(thickness, layout.Pos.y + layout.Size.y - fillTop),
                                         transform);
        DrawStateRect(pass.DrawList, pass.Impl, slider.FillTexture, fill.Min, fill.Max,
                      ToU32(slider.FillColor, alpha), rounding);
    }
    else
    {
        const glm::vec2 trackPos(layout.Pos.x,
                                 layout.Pos.y + (layout.Size.y - thickness) * 0.5f);
        const ScreenQuad track = MakeQuad(pass, entity, layout, trackPos,
                                          glm::vec2(layout.Size.x, thickness), transform);
        DrawStateRect(pass.DrawList, pass.Impl, slider.TrackTexture, track.Min, track.Max,
                      ToU32(slider.TrackColor, alpha), rounding);
        const ScreenQuad fill = MakeQuad(pass, entity, layout, trackPos,
                                         glm::vec2(handleCenter.x - layout.Pos.x, thickness),
                                         transform);
        DrawStateRect(pass.DrawList, pass.Impl, slider.FillTexture, fill.Min, fill.Max,
                      ToU32(slider.FillColor, alpha), rounding);
    }

    const ScreenQuad handle = MakeQuad(
        pass, entity, layout,
        glm::vec2(handleCenter.x - handleSize.x * 0.5f,
                  handleCenter.y - handleSize.y * 0.5f),
        handleSize, transform);
    DrawStateRect(pass.DrawList, pass.Impl, slider.HandleTexture, handle.Min, handle.Max,
                  ToU32(slider.HandleColor, alpha),
                  std::min(handle.Size().x, handle.Size().y) * 0.25f);
    pass.DrawList->AddRect(handle.Min, handle.Max, ToU32(slider.BorderColor, alpha),
                           std::min(handle.Size().x, handle.Size().y) * 0.25f,
                           ImDrawFlags_RoundCornersAll, 1.0f);

    if (slider.ShowValue)
    {
        const float fontPx = slider.FontSize * pass.Scale;
        ImFont* font = GetFont(pass.Impl, slider.FontAsset, fontPx);
        const ScreenQuad textQuad = ElementQuad(pass, entity, layout, transform);
        const float padding = 4.0f * pass.Scale;
        DrawTextBlock(pass.DrawList, font, fontPx, FormatValue(slider.Value),
                      ImVec2(textQuad.Min.x + padding, textQuad.Min.y),
                      ImVec2(std::max(textQuad.Size().x - padding * 2.0f, 0.0f),
                             textQuad.Size().y),
                      ToU32(slider.TextColor, alpha),
                      static_cast<int>(UITextAlign::Left),
                      static_cast<int>(UIVerticalAlign::Middle), false,
                      false, glm::vec2(0.0f), ToU32(glm::vec4(0.0f), alpha),
                      false, 0.0f, ToU32(glm::vec4(0.0f), alpha));
    }
}

void DrawDropdownHeader(RenderPass& pass, entt::entity entity)
{
    const UILayout& layout = pass.Doc.Layout.at(entity);
    const UIDropdownComponent& dropdown = pass.Doc.Registry.get<UIDropdownComponent>(entity);
    const UIWidgetState& state = pass.Doc.Widgets[entity];
    const VisualTransform transform = BaseVisualTransform(pass, entity);
    const ScreenQuad quad = ElementQuad(pass, entity, layout, transform);
    const float alpha = layout.EffectiveAlpha;
    const bool disabled = !layout.Interactable;
    const float hover = (disabled || pass.Doc.EditorNeutral) ? 0.0f : state.Hover;
    const float press = (disabled || pass.Doc.EditorNeutral) ? 0.0f : state.Press;
    glm::vec4 fill = Mix(dropdown.HeaderColor, dropdown.HeaderHoverColor, hover);
    fill = Mix(fill, dropdown.HeaderPressedColor, press);
    const float rounding = std::max(dropdown.CornerRadius * transform.Scale * pass.Scale, 0.0f);
    DrawStateRect(pass.DrawList, pass.Impl, dropdown.HeaderTexture, quad.Min, quad.Max,
                  ToU32(fill, alpha), rounding);
    if (dropdown.BorderWidth > 0.0f)
        pass.DrawList->AddRect(quad.Min, quad.Max, ToU32(dropdown.BorderColor, alpha),
                               rounding, ImDrawFlags_RoundCornersAll,
                               std::max(dropdown.BorderWidth * pass.Scale, 0.5f));

    std::string selected;
    if (!dropdown.Items.empty())
    {
        const int index = std::clamp(dropdown.SelectedIndex, 0,
                                     static_cast<int>(dropdown.Items.size()) - 1);
        selected = dropdown.Items[static_cast<size_t>(index)];
    }
    const float fontPx = dropdown.FontSize * pass.Scale;
    ImFont* font = GetFont(pass.Impl, dropdown.FontAsset, fontPx);
    const float padding = 14.0f * pass.Scale;
    DrawTextBlock(pass.DrawList, font, fontPx * transform.Scale, selected,
                  ImVec2(quad.Min.x + padding, quad.Min.y),
                  ImVec2(std::max(quad.Size().x - padding * 2.0f - fontPx * 0.7f, 0.0f),
                         quad.Size().y),
                  ToU32(dropdown.TextColor, alpha),
                  static_cast<int>(UITextAlign::Left),
                  static_cast<int>(UIVerticalAlign::Middle), false,
                  false, glm::vec2(0.0f), ToU32(glm::vec4(0.0f), alpha),
                  false, 0.0f, ToU32(glm::vec4(0.0f), alpha));

    const float cx = quad.Max.x - 15.0f * pass.Scale;
    const float cy = (quad.Min.y + quad.Max.y) * 0.5f;
    const float a = 5.0f * pass.Scale * transform.Scale;
    const ImU32 arrowColor = ToU32(dropdown.TextColor, alpha);
    if (state.DropdownOpen)
    {
        pass.DrawList->AddTriangleFilled(ImVec2(cx - a, cy + a * 0.55f),
                                         ImVec2(cx + a, cy + a * 0.55f),
                                         ImVec2(cx, cy - a * 0.55f), arrowColor);
    }
    else
    {
        pass.DrawList->AddTriangleFilled(ImVec2(cx - a, cy - a * 0.55f),
                                         ImVec2(cx + a, cy - a * 0.55f),
                                         ImVec2(cx, cy + a * 0.55f), arrowColor);
    }

    if (state.Dropdown > 0.001f && !dropdown.Items.empty())
    {
        RenderPass::DropdownOverlay overlay;
        overlay.Entity = entity;
        overlay.HeaderMin = quad.Min;
        overlay.HeaderMax = quad.Max;
        overlay.DropT = state.Dropdown;
        pass.Dropdowns.push_back(overlay);
    }
}

void DrawDropdownOverlays(RenderPass& pass)
{
    for (const RenderPass::DropdownOverlay& overlay : pass.Dropdowns)
    {
        if (!pass.Doc.Registry.valid(overlay.Entity) ||
            !pass.Doc.Registry.any_of<UIDropdownComponent>(overlay.Entity))
            continue;
        const UIDropdownComponent& dropdown =
            pass.Doc.Registry.get<UIDropdownComponent>(overlay.Entity);
        const UILayout& layout = pass.Doc.Layout.at(overlay.Entity);
        const float alpha = layout.EffectiveAlpha;
        const float itemH = dropdown.ItemHeight * pass.Scale;
        const float gap = dropdown.ListSpacing * pass.Scale;
        const float top = overlay.HeaderMax.y + gap;
        const int count = static_cast<int>(dropdown.Items.size());
        if (count <= 0 || itemH <= 0.0f)
            continue;
        const float fullHeight = count * itemH + (count - 1) * gap;
        const float visibleHeight = std::min(fullHeight, fullHeight * overlay.DropT);
        if (visibleHeight <= 0.25f)
            continue;
        const float bottom = std::min(top + visibleHeight, pass.ClipMax.y);
        if (bottom <= top)
            continue;
        const ImVec2 popupMin(overlay.HeaderMin.x, top);
        const ImVec2 popupMax(overlay.HeaderMax.x, bottom);
        const float rounding = dropdown.CornerRadius * pass.Scale;
        pass.DrawList->PushClipRect(popupMin, popupMax, true);
        DrawStateRect(pass.DrawList, pass.Impl, dropdown.ListTexture, popupMin,
                      ImVec2(popupMax.x, top + fullHeight),
                      ToU32(dropdown.ListColor, alpha), rounding);
        if (dropdown.BorderWidth > 0.0f)
            pass.DrawList->AddRect(ImVec2(popupMin.x, top),
                                   ImVec2(popupMax.x, top + fullHeight),
                                   ToU32(dropdown.BorderColor, alpha), rounding,
                                   ImDrawFlags_RoundCornersAll,
                                   std::max(dropdown.BorderWidth * pass.Scale, 0.5f));

        const float fontPx = dropdown.FontSize * pass.Scale;
        ImFont* font = GetFont(pass.Impl, dropdown.FontAsset, fontPx);
        int hoveredItem = -1;
        if (pass.Interactive && pass.MouseCanvas.x >= layout.Pos.x &&
            pass.MouseCanvas.x <= layout.Pos.x + layout.Size.x)
        {
            const float relativeY = pass.MouseCanvas.y - (layout.Pos.y + layout.Size.y);
            if (relativeY >= 0.0f)
            {
                const float step = std::max(dropdown.ItemHeight + dropdown.ListSpacing,
                                            0.001f);
                const int candidate = static_cast<int>(relativeY / step);
                if (candidate >= 0 && candidate < count &&
                    relativeY < count * step - dropdown.ListSpacing)
                    hoveredItem = candidate;
            }
        }
        for (int i = 0; i < count; ++i)
        {
            const float y0 = top + i * (itemH + gap);
            if (y0 >= popupMax.y)
                break;
            const float y1 = std::min(y0 + itemH, popupMax.y);
            if (i == hoveredItem)
                pass.DrawList->AddRectFilled(ImVec2(popupMin.x + 2.0f * pass.Scale, y0),
                                              ImVec2(popupMax.x - 2.0f * pass.Scale, y1),
                                              ToU32(dropdown.ItemHoverColor, alpha),
                                              3.0f * pass.Scale);
            DrawTextBlock(pass.DrawList, font, fontPx, dropdown.Items[static_cast<size_t>(i)],
                          ImVec2(popupMin.x + 12.0f * pass.Scale, y0),
                          ImVec2(std::max(popupMax.x - popupMin.x - 24.0f * pass.Scale, 0.0f),
                                 y1 - y0),
                          ToU32(dropdown.TextColor, alpha),
                          static_cast<int>(UITextAlign::Left),
                          static_cast<int>(UIVerticalAlign::Middle), false,
                          false, glm::vec2(0.0f), ToU32(glm::vec4(0.0f), alpha),
                          false, 0.0f, ToU32(glm::vec4(0.0f), alpha));
        }
        pass.DrawList->PopClipRect();
    }
}

void DrawImage(RenderPass& pass, entt::entity entity)
{
    const UILayout& layout = pass.Doc.Layout.at(entity);
    const UIImageComponent& image = pass.Doc.Registry.get<UIImageComponent>(entity);
    const VisualTransform transform = BaseVisualTransform(pass, entity);
    const ScreenQuad quad = ElementQuad(pass, entity, layout, transform);
    if (image.TexturePath.empty())
        return;
    const ImTextureID texture = TextureId(pass.Impl, image.TexturePath);
    if (texture == static_cast<ImTextureID>(nullptr))
        return;
    ImVec2 min = quad.Min;
    ImVec2 max = quad.Max;
    glm::vec4 uv = image.UVRect;
    if (image.PreserveAspect)
    {
        Texture* rawTexture = nullptr;
        if (auto found = pass.Impl.Textures.find(Paths::Resolve(image.TexturePath));
            found != pass.Impl.Textures.end())
            rawTexture = found->second.get();
        if (rawTexture && rawTexture->GetWidth() > 0 && rawTexture->GetHeight() > 0)
        {
            const float sourceW = std::abs(uv.z - uv.x) * rawTexture->GetWidth();
            const float sourceH = std::abs(uv.w - uv.y) * rawTexture->GetHeight();
            if (sourceW > 1.0f && sourceH > 1.0f)
            {
                const float targetW = max.x - min.x;
                const float targetH = max.y - min.y;
                const float sourceAspect = sourceW / sourceH;
                float drawW = targetW;
                float drawH = drawW / sourceAspect;
                if (drawH > targetH)
                {
                    drawH = targetH;
                    drawW = drawH * sourceAspect;
                }
                const float offsetX = (targetW - drawW) * 0.5f;
                const float offsetY = (targetH - drawH) * 0.5f;
                min = ImVec2(min.x + offsetX, min.y + offsetY);
                max = ImVec2(min.x + drawW, min.y + drawH);
            }
        }
    }
    const float rounding = std::max(image.CornerRadius * transform.Scale * pass.Scale, 0.0f);
    // Texture::LoadFromFile stores the first atlas row at the bottom of the
    // image (OpenGL convention), so authored top-left UVs are flipped here.
    pass.DrawList->AddImageRounded(texture, min, max, ImVec2(uv.x, 1.0f - uv.y),
                                   ImVec2(uv.z, 1.0f - uv.w),
                                   ToU32(image.Tint, layout.EffectiveAlpha), rounding,
                                   ImDrawFlags_RoundCornersAll);
}

void DrawTextComponent(RenderPass& pass, entt::entity entity)
{
    const UILayout& layout = pass.Doc.Layout.at(entity);
    const UITextComponent& text = pass.Doc.Registry.get<UITextComponent>(entity);
    const VisualTransform transform = BaseVisualTransform(pass, entity);
    const ScreenQuad quad = ElementQuad(pass, entity, layout, transform);
    const float fontPx = text.FontSize * pass.Scale;
    ImFont* font = GetFont(pass.Impl, text.FontAsset, fontPx);
    const float alpha = layout.EffectiveAlpha;
    const glm::vec2 shadowOffset = text.ShadowOffset * transform.Scale * pass.Scale;
    DrawTextBlock(pass.DrawList, font, fontPx * transform.Scale, text.Text,
                  quad.Min, quad.Size(), ToU32(text.Color, alpha),
                  text.HorizontalAlignment, text.VerticalAlignment, text.WordWrap,
                  text.Shadow, shadowOffset, ToU32(text.ShadowColor, alpha),
                  text.Outline, text.OutlineSize * pass.Scale,
                  ToU32(text.OutlineColor, alpha));
}

void DrawElement(RenderPass& pass, entt::entity entity)
{
    if (!pass.Doc.Registry.valid(entity) ||
        !pass.Doc.Registry.any_of<UIRectComponent>(entity))
        return;
    if (pass.Doc.Registry.any_of<UIButtonComponent>(entity))
        DrawButton(pass, entity);
    else if (pass.Doc.Registry.any_of<UISliderComponent>(entity))
        DrawSlider(pass, entity);
    else if (pass.Doc.Registry.any_of<UIDropdownComponent>(entity))
        DrawDropdownHeader(pass, entity);
    else if (pass.Doc.Registry.any_of<UIImageComponent>(entity))
        DrawImage(pass, entity);
    else if (pass.Doc.Registry.any_of<UITextComponent>(entity))
        DrawTextComponent(pass, entity);
}

void UpdateSliderFromMouse(RenderPass& pass, entt::entity entity, const UILayout& layout)
{
    UISliderComponent& slider = pass.Doc.Registry.get<UISliderComponent>(entity);
    const float handleWidth = std::clamp(slider.HandleWidth, 2.0f,
                                         std::max(layout.Size.x, 2.0f));
    const float handleHeight = std::clamp(slider.HandleHeight, 2.0f,
                                          std::max(layout.Size.y, 2.0f));
    const float width = std::max(layout.Size.x - handleWidth, 1.0f);
    const float height = std::max(layout.Size.y - handleHeight, 1.0f);
    float ratio = 0.0f;
    if (slider.Vertical)
        ratio = (layout.Pos.y + layout.Size.y - handleHeight * 0.5f -
                 pass.MouseCanvas.y) / height;
    else
        ratio = (pass.MouseCanvas.x - layout.Pos.x - handleWidth * 0.5f) / width;
    ratio = Clamp01(ratio);
    float value = slider.Min + ratio * (slider.Max - slider.Min);
    if (slider.Step > 1e-6f)
        value = slider.Min + std::round((value - slider.Min) / slider.Step) * slider.Step;
    value = std::clamp(value, std::min(slider.Min, slider.Max),
                       std::max(slider.Min, slider.Max));
    if (std::abs(value - slider.Value) <= 1e-6f)
        return;
    slider.Value = value;
    pass.Doc.Dirty = true;
    if (slider.OnValueChanged)
    {
        std::function<void(float)> callback = slider.OnValueChanged;
        UISystem::Get().QueueCallback([callback, value]() { callback(value); });
    }
}

void HandleInput(RenderPass& pass)
{
    if (!pass.Interactive)
    {
        for (auto& [_, state] : pass.Doc.Widgets)
        {
            state.PressedInside = false;
            state.DraggingSlider = false;
            state.DropdownOpen = false;
        }
        return;
    }
    const glm::vec2 mouse = pass.MouseCanvas;
    auto inRect = [&](entt::entity entity) -> bool
    {
        const UILayout* layout = UISystem::Get().GetLayout(pass.Doc, entity);
        return layout && layout->Visible &&
               mouse.x >= layout->Pos.x && mouse.y >= layout->Pos.y &&
               mouse.x <= layout->Pos.x + layout->Size.x &&
               mouse.y <= layout->Pos.y + layout->Size.y;
    };
    auto headerBottom = [&](entt::entity entity) -> float
    {
        const UILayout& layout = pass.Doc.Layout.at(entity);
        return layout.Pos.y + layout.Size.y;
    };

    if (!pass.MouseDown)
    {
        for (auto& [_, state] : pass.Doc.Widgets)
            state.DraggingSlider = false;
    }

    // Open dropdown lists are hit-tested before the ordinary element tree.
    bool clickConsumedByList = false;
    if (pass.Clicked)
    {
        for (auto it = pass.Doc.DrawOrder.rbegin(); it != pass.Doc.DrawOrder.rend(); ++it)
        {
            const entt::entity entity = *it;
            UIWidgetState& state = pass.Doc.Widgets[entity];
            if (!state.DropdownOpen || !pass.Doc.Registry.any_of<UIDropdownComponent>(entity))
                continue;
            const UILayout& layout = pass.Doc.Layout.at(entity);
            if (!layout.Visible)
                continue;
            UIDropdownComponent& dropdown = pass.Doc.Registry.get<UIDropdownComponent>(entity);
            if (dropdown.Items.empty())
                continue;
            const float gap = std::max(dropdown.ListSpacing, 0.0f);
            const float step = std::max(dropdown.ItemHeight + gap, 0.001f);
            const float top = headerBottom(entity) + gap;
            const float bottom = top + static_cast<float>(dropdown.Items.size()) * step - gap;
            if (mouse.x < layout.Pos.x || mouse.x > layout.Pos.x + layout.Size.x ||
                mouse.y < top || mouse.y > bottom)
                continue;
            const int index = static_cast<int>((mouse.y - top) / step);
            if (index < 0 || index >= static_cast<int>(dropdown.Items.size()))
                continue;
            const std::string selected = dropdown.Items[static_cast<size_t>(index)];
            const bool changed = dropdown.SelectedIndex != index;
            dropdown.SelectedIndex = index;
            state.DropdownOpen = false;
            pass.Doc.Dirty = true;
            if (changed && dropdown.OnSelectionChanged)
            {
                std::function<void(int, const std::string&)> callback =
                    dropdown.OnSelectionChanged;
                UISystem::Get().QueueCallback([callback, index, selected]()
                                              { callback(index, selected); });
            }
            clickConsumedByList = true;
            break;
        }
    }

    if (pass.Clicked && !clickConsumedByList)
    {
        bool onOpenHeader = false;
        for (entt::entity entity : pass.Doc.DrawOrder)
        {
            const UIWidgetState& state = pass.Doc.Widgets[entity];
            if (state.DropdownOpen && inRect(entity))
            {
                onOpenHeader = true;
                break;
            }
        }
        if (!onOpenHeader)
        {
            for (auto& [_, state] : pass.Doc.Widgets)
                state.DropdownOpen = false;
        }
    }

    pass.PopupBlocksHover = false;
    for (entt::entity entity : pass.Doc.DrawOrder)
    {
        const UIWidgetState& state = pass.Doc.Widgets[entity];
        if (!state.DropdownOpen || !pass.Doc.Registry.any_of<UIDropdownComponent>(entity))
            continue;
        const UILayout& layout = pass.Doc.Layout.at(entity);
        if (!layout.Visible)
            continue;
        const UIDropdownComponent& dropdown = pass.Doc.Registry.get<UIDropdownComponent>(entity);
        const float gap = std::max(dropdown.ListSpacing, 0.0f);
        const float step = std::max(dropdown.ItemHeight + gap, 0.001f);
        const float top = layout.Pos.y + layout.Size.y + gap;
        const float bottom = top + static_cast<float>(dropdown.Items.size()) * step - gap;
        if (mouse.x >= layout.Pos.x && mouse.x <= layout.Pos.x + layout.Size.x &&
            mouse.y >= top && mouse.y <= bottom)
            pass.PopupBlocksHover = true;
    }

    for (auto it = pass.Doc.DrawOrder.rbegin(); it != pass.Doc.DrawOrder.rend(); ++it)
    {
        const entt::entity entity = *it;
        UIWidgetState& state = pass.Doc.Widgets[entity];
        if (!state.DraggingSlider || !pass.Doc.Registry.any_of<UISliderComponent>(entity))
            continue;
        const UILayout& layout = pass.Doc.Layout.at(entity);
        if (!layout.Visible || !layout.Interactable)
        {
            state.DraggingSlider = false;
            continue;
        }
        if (pass.MouseDown)
            UpdateSliderFromMouse(pass, entity, layout);
    }

    if (pass.Released)
    {
        for (entt::entity entity : pass.Doc.DrawOrder)
        {
            UIWidgetState& state = pass.Doc.Widgets[entity];
            if (!state.PressedInside)
                continue;
            state.PressedInside = false;
            if (pass.Doc.Registry.any_of<UIButtonComponent>(entity) &&
                inRect(entity) && pass.Doc.Layout.at(entity).Interactable &&
                !pass.PopupBlocksHover)
            {
                UIButtonComponent& button = pass.Doc.Registry.get<UIButtonComponent>(entity);
                if (button.OnClick)
                {
                    std::function<void()> callback = button.OnClick;
                    UISystem::Get().QueueCallback([callback]() { callback(); });
                }
            }
        }
    }

    if (!pass.Clicked || clickConsumedByList)
        return;
    for (auto it = pass.Doc.DrawOrder.rbegin(); it != pass.Doc.DrawOrder.rend(); ++it)
    {
        const entt::entity entity = *it;
        const UILayout& layout = pass.Doc.Layout.at(entity);
        if (!layout.Visible || !layout.Interactable || !inRect(entity) ||
            pass.PopupBlocksHover)
            continue;
        UIWidgetState& state = pass.Doc.Widgets[entity];
        if (pass.Doc.Registry.any_of<UIButtonComponent>(entity))
        {
            state.PressedInside = true;
        }
        else if (pass.Doc.Registry.any_of<UISliderComponent>(entity))
        {
            state.DraggingSlider = true;
            UpdateSliderFromMouse(pass, entity, layout);
        }
        else if (pass.Doc.Registry.any_of<UIDropdownComponent>(entity))
        {
            state.DropdownOpen = !state.DropdownOpen;
        }
        // The topmost element always consumes the click, so a full-screen
        // group cannot leak editor/preview clicks to controls underneath it.
        break;
    }
}

float WidgetDuration(RenderPass& pass, entt::entity entity, float fallback)
{
    if (const auto* animation = pass.Doc.Registry.try_get<UIAnimationComponent>(entity))
        return std::max(animation->Duration, 0.01f);
    return fallback;
}

int WidgetEase(RenderPass& pass, entt::entity entity)
{
    if (const auto* animation = pass.Doc.Registry.try_get<UIAnimationComponent>(entity))
        return std::clamp(animation->Ease, 0, 24);
    return 5;
}

void UpdateWidgetStates(RenderPass& pass, float delta)
{
    const entt::entity hit = pass.Interactive
        ? UISystem::Get().HitTest(pass.Doc, pass.MouseCanvas, true) : entt::null;
    for (entt::entity entity : pass.Doc.DrawOrder)
    {
        const bool hasButton = pass.Doc.Registry.any_of<UIButtonComponent>(entity);
        const bool hasDropdown = pass.Doc.Registry.any_of<UIDropdownComponent>(entity);
        const bool hasSlider = pass.Doc.Registry.any_of<UISliderComponent>(entity);
        if (!hasButton && !hasDropdown && !hasSlider)
            continue;
        UIWidgetState& state = pass.Doc.Widgets[entity];
        const UILayout& layout = pass.Doc.Layout.at(entity);
        const ImGuiID id = ImHashStr(pass.Doc.Path.c_str()) ^
                           (static_cast<ImGuiID>(static_cast<uint32_t>(entity)) *
                            2654435761u);
        const iam_ease_desc ease = iam_ease_preset(WidgetEase(pass, entity));
        const bool enabled = pass.Interactive && layout.Visible && layout.Interactable;
        const bool hovered = enabled && !pass.PopupBlocksHover && hit == entity;
        state.Hovered = hovered;
        if (hasButton)
        {
            const float duration = WidgetDuration(pass, entity, 0.14f);
            state.Hover = iam_tween_float(id, 0x1001u, hovered ? 1.0f : 0.0f,
                                          duration, ease, iam_policy_crossfade, delta);
            const bool pressed = hovered && state.PressedInside && pass.MouseDown;
            state.Pressed = pressed;
            state.Press = iam_tween_float(id, 0x1002u, pressed ? 1.0f : 0.0f,
                                          duration * 0.6f, ease, iam_policy_crossfade, delta);
        }
        if (hasDropdown)
        {
            const float duration = WidgetDuration(pass, entity, 0.18f);
            state.Hover = iam_tween_float(id, 0x1001u, hovered ? 1.0f : 0.0f,
                                          duration, ease, iam_policy_crossfade, delta);
            state.Pressed = false;
            state.Press = iam_tween_float(id, 0x1002u,
                                          (hovered && pass.MouseDown) ? 1.0f : 0.0f,
                                          duration * 0.6f, ease, iam_policy_crossfade, delta);
            const float target = state.DropdownOpen ? 1.0f : 0.0f;
            state.Dropdown = iam_tween_float(id, 0x1003u, target, duration, ease,
                                             iam_policy_crossfade, delta);
        }
        if (hasSlider)
        {
            state.Hover = iam_tween_float(id, 0x1001u, hovered ? 1.0f : 0.0f,
                                          0.1f, ease, iam_policy_crossfade, delta);
        }
    }
}

void RenderDocumentInternal(RenderPass& pass, float delta)
{
    UIDocument& doc = pass.Doc;
    if (doc.LayoutDirty)
        UISystem::Get().RebuildLayout(doc);

    // Fonts must be in the atlas before any text is measured or drawn.  A new
    // (font asset, pixel size) pair can appear while a document is loaded.
    PreloadFonts(pass.Impl, doc, pass.Scale);
    UISystem::Get().PrepareFonts();

    const ImGuiIO& io = ImGui::GetIO();
    pass.MouseCanvas = glm::vec2(0.0f);
    pass.MouseDown = false;
    pass.Clicked = false;
    pass.Released = false;
    if (io.MousePos.x > -FLT_MAX * 0.5f && pass.Scale > 0.0f)
    {
        pass.MouseCanvas.x = (io.MousePos.x - pass.Origin.x) / pass.Scale;
        pass.MouseCanvas.y = (io.MousePos.y - pass.Origin.y) / pass.Scale;
    }
    pass.MouseDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    pass.Clicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    pass.Released = ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    pass.PopupBlocksHover = false;
    pass.Dropdowns.clear();

    HandleInput(pass);
    if (!doc.EditorNeutral)
        UpdateWidgetStates(pass, delta);

    pass.DrawList->PushClipRect(pass.ClipMin, pass.ClipMax, true);
    for (entt::entity entity : doc.DrawOrder)
    {
        const auto layoutIt = doc.Layout.find(entity);
        if (layoutIt == doc.Layout.end() || !layoutIt->second.Visible ||
            layoutIt->second.EffectiveAlpha <= 0.001f)
            continue;
        DrawElement(pass, entity);
    }
    DrawDropdownOverlays(pass);
    pass.DrawList->PopClipRect();
}

} // namespace

// ---------------------------------------------------------------------------
// Rendering entry points
// ---------------------------------------------------------------------------

void UISystem::PrepareFonts()
{
    if (!m_Impl->FontsDirty)
        return;
    m_Impl->FontsDirty = false;
    if (!ImGui::GetCurrentContext())
        return;
    ImGuiIO& io = ImGui::GetIO();
    if (!io.Fonts)
        return;
    io.Fonts->Build();
    if (io.Fonts->TexID != static_cast<ImTextureID>(nullptr))
    {
        ImGui_ImplOpenGL3_DestroyFontsTexture();
        ImGui_ImplOpenGL3_CreateFontsTexture();
    }
}

void UISystem::SetPaused(bool paused)
{
    m_Impl->Paused = paused;
}

bool UISystem::IsPaused() const
{
    return m_Impl->Paused;
}

void UISystem::RenderAll(ImDrawList* drawList, glm::vec2 viewportPos,
                         glm::vec2 viewportSize, float delta, bool interactive)
{
    if (!drawList || viewportSize.x <= 0.0f || viewportSize.y <= 0.0f)
        return;
    const std::vector<std::string> paths = ActiveDocumentPaths();
    for (const std::string& path : paths)
    {
        if (UIDocument* doc = FindDocument(path);
            doc && (!m_Impl->Paused || doc->ActiveInPause))
            UpdateAnimations(*doc, delta);
    }
    for (const std::string& path : paths)
    {
        UIDocument* doc = FindDocument(path);
        if (!doc || doc->CanvasWidth <= 0 || doc->CanvasHeight <= 0)
            continue;
        if (m_Impl->Paused && !doc->ActiveInPause)
            continue;
        const float uniformScale = std::min(viewportSize.x / static_cast<float>(doc->CanvasWidth),
                                            viewportSize.y / static_cast<float>(doc->CanvasHeight));
        const glm::vec2 canvasSize(static_cast<float>(doc->CanvasWidth) * uniformScale,
                                   static_cast<float>(doc->CanvasHeight) * uniformScale);
        const glm::vec2 origin = viewportPos + (viewportSize - canvasSize) * 0.5f;
        RenderPass pass{*doc, *m_Impl};
        pass.DrawList = drawList;
        pass.ClipMin = ToIm(viewportPos);
        pass.ClipMax = ImVec2(viewportPos.x + viewportSize.x,
                              viewportPos.y + viewportSize.y);
        pass.Origin = ToIm(origin);
        pass.Scale = uniformScale;
        pass.Interactive = interactive;
        RenderDocumentInternal(pass, delta);
    }
    FlushCallbacks();
}

void UISystem::RenderDocument(const std::string& path, ImDrawList* drawList,
                              glm::vec2 clipMin, glm::vec2 clipMax,
                              glm::vec2 canvasOrigin, float canvasScale,
                              float delta, bool interactive)
{
    UIDocument* doc = FindDocument(path);
    if (!doc || !drawList || canvasScale <= 0.0f)
        return;
    UpdateAnimations(*doc, delta);
    RenderPass pass{*doc, *m_Impl};
    pass.DrawList = drawList;
    pass.ClipMin = ToIm(clipMin);
    pass.ClipMax = ToIm(clipMax);
    pass.Origin = ToIm(canvasOrigin);
    pass.Scale = canvasScale;
    pass.Interactive = interactive;
    RenderDocumentInternal(pass, delta);
    FlushCallbacks();
}

void UISystem::QueueCallback(std::function<void()> callback)
{
    if (callback)
        m_Impl->PendingCallbacks.push_back(std::move(callback));
}

void UISystem::FlushCallbacks()
{
    while (!m_Impl->PendingCallbacks.empty())
    {
        std::vector<std::function<void()>> batch;
        batch.swap(m_Impl->PendingCallbacks);
        m_Impl->ExecutingCallbacks.swap(batch);
        for (auto& callback : m_Impl->ExecutingCallbacks)
        {
            try
            {
                if (callback)
                    callback();
            }
            catch (const std::exception& error)
            {
                BINAX_LOG_ERROR("BinaxUI callback failed: {}", error.what());
            }
        }
        m_Impl->ExecutingCallbacks.clear();
        m_Impl->ExecutingCallbacks.swap(batch);
        batch.clear();
    }
}

// ---------------------------------------------------------------------------
// Lua-facing mutations
// ---------------------------------------------------------------------------

void UISystem::SetVisible(UIDocument& doc, entt::entity entity, bool visible)
{
    if (auto* rect = doc.Registry.try_get<UIRectComponent>(entity))
    {
        rect->Visible = visible;
        doc.Dirty = true;
        doc.LayoutDirty = true;
    }
}

bool UISystem::IsVisible(const UIDocument& doc, entt::entity entity) const
{
    const auto* rect = doc.Registry.try_get<UIRectComponent>(entity);
    return rect && rect->Visible;
}

void UISystem::SetAlpha(UIDocument& doc, entt::entity entity, float alpha)
{
    if (!ValidEntity(doc.Registry, entity))
        return;
    UICanvasGroupComponent& group =
        doc.Registry.get_or_emplace<UICanvasGroupComponent>(entity);
    group.Alpha = Clamp01(alpha);
    doc.Dirty = true;
    doc.LayoutDirty = true;
}

void UISystem::SetText(UIDocument& doc, entt::entity entity, const std::string& text)
{
    if (auto* component = doc.Registry.try_get<UITextComponent>(entity))
    {
        component->Text = text;
        doc.Dirty = true;
        return;
    }
    if (auto* button = doc.Registry.try_get<UIButtonComponent>(entity))
    {
        button->Text = text;
        doc.Dirty = true;
        return;
    }
    if (auto* dropdown = doc.Registry.try_get<UIDropdownComponent>(entity);
        dropdown && !dropdown->Items.empty())
    {
        const int index = std::clamp(dropdown->SelectedIndex, 0,
                                     static_cast<int>(dropdown->Items.size()) - 1);
        dropdown->Items[static_cast<size_t>(index)] = text;
        doc.Dirty = true;
    }
}

std::string UISystem::GetText(const UIDocument& doc, entt::entity entity) const
{
    if (const auto* component = doc.Registry.try_get<UITextComponent>(entity))
        return component->Text;
    if (const auto* button = doc.Registry.try_get<UIButtonComponent>(entity))
        return button->Text;
    if (const auto* dropdown = doc.Registry.try_get<UIDropdownComponent>(entity))
    {
        if (dropdown->Items.empty())
            return {};
        const int index = std::clamp(dropdown->SelectedIndex, 0,
                                     static_cast<int>(dropdown->Items.size()) - 1);
        return dropdown->Items[static_cast<size_t>(index)];
    }
    return {};
}

void UISystem::SetValue(UIDocument& doc, entt::entity entity, float value)
{
    if (auto* slider = doc.Registry.try_get<UISliderComponent>(entity))
    {
        const float low = std::min(slider->Min, slider->Max);
        const float high = std::max(slider->Min, slider->Max);
        value = std::clamp(value, low, high);
        if (slider->Step > 1e-6f)
            value = slider->Min +
                    std::round((value - slider->Min) / slider->Step) * slider->Step;
        slider->Value = std::clamp(value, low, high);
        doc.Dirty = true;
    }
}

float UISystem::GetValue(const UIDocument& doc, entt::entity entity) const
{
    const auto* slider = doc.Registry.try_get<UISliderComponent>(entity);
    return slider ? slider->Value : 0.0f;
}

void UISystem::SetSelectedIndex(UIDocument& doc, entt::entity entity, int index)
{
    if (auto* dropdown = doc.Registry.try_get<UIDropdownComponent>(entity))
    {
        if (dropdown->Items.empty())
            return;
        dropdown->SelectedIndex = std::clamp(index, 0,
                                             static_cast<int>(dropdown->Items.size()) - 1);
        doc.Dirty = true;
    }
}

int UISystem::GetSelectedIndex(const UIDocument& doc, entt::entity entity) const
{
    const auto* dropdown = doc.Registry.try_get<UIDropdownComponent>(entity);
    return dropdown ? dropdown->SelectedIndex : -1;
}

void UISystem::SetImage(UIDocument& doc, entt::entity entity, const std::string& assetPath)
{
    if (auto* image = doc.Registry.try_get<UIImageComponent>(entity))
    {
        image->TexturePath = assetPath;
        doc.Dirty = true;
    }
}

void UISystem::SetPosition(UIDocument& doc, entt::entity entity, glm::vec2 position)
{
    if (auto* rect = doc.Registry.try_get<UIRectComponent>(entity))
    {
        rect->Position = position;
        doc.Dirty = true;
        doc.LayoutDirty = true;
    }
}

void UISystem::SetSize(UIDocument& doc, entt::entity entity, glm::vec2 size)
{
    if (auto* rect = doc.Registry.try_get<UIRectComponent>(entity))
    {
        rect->Size = glm::vec2(std::max(size.x, 0.0f), std::max(size.y, 0.0f));
        doc.Dirty = true;
        doc.LayoutDirty = true;
    }
}

} // namespace Binax::UI
