#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace Binax
{
    // Project-wide physics layer configuration (resources/physics_layers.bxdata).
    // Layers 0..7 are built-in: their names are fixed, but their collision
    // matrix cells can still be edited. Layers 8..31 can be renamed.
    struct PhysicsLayerSettings
    {
        static constexpr int LayerCount   = 32;
        static constexpr int BuiltinCount = 8;
        static constexpr int Version      = 1;

        std::array<std::string, LayerCount> Names;
        std::array<std::array<bool, LayerCount>, LayerCount> Collision{};

        PhysicsLayerSettings();
        void ResetToDefaults();

        static bool IsValidLayer(int layer) { return layer >= 0 && layer < LayerCount; }
        static bool IsBuiltin(int layer) { return layer >= 0 && layer < BuiltinCount; }
        static int ClampLayer(int layer);

        // Fixed name for a built-in layer, nullptr for user layers.
        static const char *BuiltinName(int layer);

        bool ShouldCollide(int a, int b) const;
        void SetCollide(int a, int b, bool enabled);   // keeps the matrix symmetric
        uint32_t GetCollisionMask(int layer) const;    // row of the matrix as a bit mask
        void SetCollisionMask(int layer, uint32_t mask); // symmetric

        // Case-insensitive name lookup; returns -1 when the name is unknown.
        int FindLayerByName(std::string_view name) const;
        std::string GetLayerName(int layer) const;

        // The settings used by the physics filters and the editor. Loaded once
        // at startup from resources/physics_layers.bxdata.
        static PhysicsLayerSettings &Active();
    };

    class PhysicsLayerSettingsSerializer
    {
    public:
        static bool Save(const PhysicsLayerSettings &s, const std::string &filepath);
        static bool Load(PhysicsLayerSettings &s, const std::string &filepath);
    };
}
