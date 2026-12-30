#include "Assets/AssetSystemSelfTest.h"

#include "Assets/AssetSystem.h"
#include "Assets/ImportCache.h"
#include "Utils/Paths.h"

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace Binax {

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

int g_Failures = 0;

void Check(bool ok, const std::string& what)
{
    std::cout << (ok ? "[PASS] " : "[FAIL] ") << what << '\n';
    if (!ok) ++g_Failures;
}

bool WriteBytes(const fs::path& path, const std::vector<uint8_t>& bytes)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) return false;
    if (!bytes.empty())
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
    file.flush();
    return file.good();
}

bool WriteText(const fs::path& path, const std::string& text)
{
    return WriteBytes(path, std::vector<uint8_t>(text.begin(), text.end()));
}

void PutLE16(std::vector<uint8_t>& out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>(value >> 8));
}

void PutLE32(std::vector<uint8_t>& out, uint32_t value)
{
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((value >> (i * 8)) & 0xFF));
}

std::vector<uint8_t> MakeBmp(int width, int height, uint8_t tint)
{
    const int stride = (width * 3 + 3) & ~3;
    const uint32_t pixelBytes = static_cast<uint32_t>(stride * height);
    std::vector<uint8_t> bmp;
    bmp.insert(bmp.end(), {'B', 'M'});
    PutLE32(bmp, 54 + pixelBytes);
    PutLE32(bmp, 0);
    PutLE32(bmp, 54);
    PutLE32(bmp, 40);
    PutLE32(bmp, static_cast<uint32_t>(width));
    PutLE32(bmp, static_cast<uint32_t>(height));
    PutLE16(bmp, 1);
    PutLE16(bmp, 24);
    PutLE32(bmp, 0);
    PutLE32(bmp, pixelBytes);
    PutLE32(bmp, 2835);
    PutLE32(bmp, 2835);
    PutLE32(bmp, 0);
    PutLE32(bmp, 0);
    for (int y = height - 1; y >= 0; --y)
    {
        for (int x = 0; x < width; ++x)
        {
            bmp.push_back(static_cast<uint8_t>(40 + tint + x * 23));
            bmp.push_back(static_cast<uint8_t>(20 + y * 37));
            bmp.push_back(static_cast<uint8_t>(80 + tint));
        }
        while (static_cast<int>(bmp.size()) % 4 != 0)
            bmp.push_back(0);
    }
    return bmp;
}

std::vector<uint8_t> MakeWav()
{
    const uint16_t channels = 1;
    const uint32_t sampleRate = 8000;
    const uint16_t bits = 16;
    const uint32_t frames = 800;
    const uint32_t dataSize = frames * channels * (bits / 8);
    std::vector<uint8_t> wav;
    wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
    PutLE32(wav, 36 + dataSize);
    wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    PutLE32(wav, 16);
    PutLE16(wav, 1);
    PutLE16(wav, channels);
    PutLE32(wav, sampleRate);
    PutLE32(wav, sampleRate * channels * (bits / 8));
    PutLE16(wav, channels * (bits / 8));
    PutLE16(wav, bits);
    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    PutLE32(wav, dataSize);
    for (uint32_t i = 0; i < frames; ++i)
    {
        const int16_t sample = static_cast<int16_t>(
            std::sin(6.2831853f * 440.0f * static_cast<float>(i) / sampleRate) * 8000.0f);
        PutLE16(wav, static_cast<uint16_t>(sample));
    }
    return wav;
}

std::string TriangleObj(const char* name)
{
    return std::string("o ") + name + "\n"
           "v 0 0 0\n"
           "v 1 0 0\n"
           "v 0 1 0\n"
           "vt 0 0\nvt 1 0\nvt 0 1\n"
           "vn 0 0 1\n"
           "f 1/1/1 2/2/2 3/3/3\n";
}

bool WaitForAsset(AssetSystem& system, const AssetGuid& guid, uint32_t timeoutMs = 10000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        system.Tick(0.016f);
        const AssetState state = system.GetState(guid);
        if (state == AssetState::Ready || state == AssetState::Failed)
            return true;
        std::this_thread::sleep_for(2ms);
    }
    return false;
}

template <typename Predicate>
bool WaitUntil(AssetSystem& system, Predicate predicate, uint32_t timeoutMs = 10000)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        system.Tick(0.016f);
        if (predicate())
            return true;
        std::this_thread::sleep_for(3ms);
    }
    return predicate();
}

size_t CacheFileCount(const fs::path& cacheDir, const AssetGuid& guid)
{
    std::error_code ec;
    size_t count = 0;
    const fs::path dir = cacheDir / Paths::FromUtf8(guid);
    if (!fs::is_directory(dir, ec) || ec)
        return 0;
    for (const auto& entry : fs::directory_iterator(dir, ec))
        if (!ec && entry.is_regular_file(ec) &&
            entry.path().extension() == ".bximport")
            ++count;
    return count;
}

} // namespace

bool RunAssetSystemSelfTest()
{
    g_Failures = 0;
    AssetSystem& system = AssetSystem::Get();
    const fs::path temp = fs::temp_directory_path() /
        ("binax_asset_selftest_" + GenerateAssetGuid());
    const fs::path root = temp / "AssetTest";
    const fs::path resources = root / "resources";
    const fs::path projectFile = root / "asset_test.bxproj";
    std::error_code ec;
    fs::remove_all(temp, ec);
    fs::create_directories(resources, ec);

    const AssetGuid metaGuid = GenerateAssetGuid();
    Check(IsValidAssetGuid(metaGuid), "generated asset GUID has canonical 32-hex format");
    Check(!IsValidAssetGuid("not-a-guid") && !IsValidAssetGuid(metaGuid.substr(1)),
          "invalid GUIDs are rejected");

    {
        AssetMeta meta;
        meta.guid = metaGuid;
        meta.type = AssetType::Texture;
        meta.source = "resources/settings_roundtrip.png";
        meta.texture.sRGB = false;
        meta.texture.maxSize = 512;
        meta.texture.wrapU = TextureWrap::Clamp;
        meta.texture.filter = TextureFilter::Nearest;
        meta.dependencies = {GenerateAssetGuid()};
        nlohmann::json json = meta.ToJson();
        AssetMeta parsed;
        std::string parseError;
        Check(AssetMeta::FromJson(json, parsed, parseError) &&
              parsed.texture.maxSize == 512 && !parsed.texture.sRGB &&
              parsed.texture.wrapU == TextureWrap::Clamp &&
              parsed.dependencies == meta.dependencies,
              ".bxmeta settings and GUID dependencies round-trip");
        json["version"] = 99;
        Check(!AssetMeta::FromJson(json, parsed, parseError) && !parseError.empty(),
              "unsupported .bxmeta version is rejected with a diagnostic");
    }

    std::string error;
    Check(AssetSystem::CreateProject(projectFile, "Asset Pipeline SelfTest", error),
          "create .bxproj project: " + error);
    Check(system.OpenProject(projectFile, error), "open .bxproj project: " + error);

    const fs::path checkerPath = resources / "checker.bmp";
    const fs::path trianglePath = resources / "triangle.obj";
    const fs::path propPath = resources / "prop.obj";
    const fs::path propTexturePath = resources / "prop_tex.bmp";
    const fs::path tonePath = resources / "tone.wav";
    const fs::path asyncPath = resources / "async.bmp";
    const fs::path brokenPath = resources / "broken.png";
    const fs::path cycleAPath = resources / "cycle_a.bmp";
    const fs::path cycleBPath = resources / "cycle_b.bmp";
    const fs::path missingDepPath = resources / "missing_dep.bmp";

    Check(WriteBytes(checkerPath, MakeBmp(4, 4, 5)), "write test BMP texture");
    const std::string triangleObj = TriangleObj("Triangle");
    const std::string propObj = TriangleObj("Prop");
    Check(WriteBytes(trianglePath, std::vector<uint8_t>(triangleObj.begin(), triangleObj.end())),
          "write test OBJ triangle");
    Check(WriteBytes(propPath, std::vector<uint8_t>(propObj.begin(), propObj.end())),
          "write dependent test model");
    Check(WriteBytes(propTexturePath, MakeBmp(2, 2, 30)), "write model dependency texture");
    Check(WriteBytes(tonePath, MakeWav()), "write test WAV");
    Check(WriteBytes(asyncPath, MakeBmp(3, 3, 60)), "write async/reload texture");
    Check(WriteBytes(brokenPath, {'n', 'o', 't', ' ', 'a', 'n', ' ', 'i', 'm', 'a', 'g', 'e'}),
          "write intentionally broken texture");
    Check(WriteBytes(cycleAPath, MakeBmp(2, 2, 70)), "write dependency cycle asset A");
    Check(WriteBytes(cycleBPath, MakeBmp(2, 2, 80)), "write dependency cycle asset B");
    Check(WriteBytes(missingDepPath, MakeBmp(2, 2, 90)), "write missing-dependency test asset");

    Check(system.RefreshProject(error), "rescan project resources: " + error);
    Check(system.SaveProject(error), "save project GUID table: " + error);

    AssetGuid checkerGuid, triangleGuid, propGuid, propTextureGuid, toneGuid;
    AssetGuid asyncGuid, brokenGuid, cycleAGuid, cycleBGuid, missingDepGuid;
    Check(system.FindGuidBySource("resources/checker.bmp", checkerGuid) &&
          system.FindGuidBySource("resources/triangle.obj", triangleGuid) &&
          system.FindGuidBySource("resources/prop.obj", propGuid) &&
          system.FindGuidBySource("resources/prop_tex.bmp", propTextureGuid) &&
          system.FindGuidBySource("resources/tone.wav", toneGuid) &&
          system.FindGuidBySource("resources/async.bmp", asyncGuid) &&
          system.FindGuidBySource("resources/broken.png", brokenGuid) &&
          system.FindGuidBySource("resources/cycle_a.bmp", cycleAGuid) &&
          system.FindGuidBySource("resources/cycle_b.bmp", cycleBGuid) &&
          system.FindGuidBySource("resources/missing_dep.bmp", missingDepGuid),
          "source lookup resolves every asset to its .bxmeta GUID");
    Check(system.GetProject().GetAssets().size() == 10,
          "project lists ten scanned assets under GUID keys");
    {
        std::ifstream projectFileIn(projectFile);
        nlohmann::json projectJson;
        projectFileIn >> projectJson;
        bool guidsOnly = projectJson.contains("assets") && projectJson["assets"].is_object() &&
                         projectJson["assets"].size() == 10;
        for (const auto& [guid, asset] : projectJson["assets"].items())
            guidsOnly = guidsOnly && IsValidAssetGuid(guid) && asset.contains("type") &&
                        asset.contains("source");
        Check(guidsOnly, ".bxproj asset table is keyed by GUID and contains no path references");
    }

    // --- Texture import settings, cache and resource sharing -----------------
    TextureImportSettings textureSettings;
    textureSettings.sRGB = false;
    textureSettings.flipY = false;
    textureSettings.generateMipmaps = true;
    textureSettings.maxSize = 2;
    textureSettings.wrapU = TextureWrap::Clamp;
    textureSettings.wrapV = TextureWrap::Clamp;
    textureSettings.filter = TextureFilter::Nearest;
    Check(system.SetTextureSettings(checkerGuid, textureSettings, error),
          "save texture import settings: " + error);
    AssetError loadError;
    auto checker = system.LoadTexture(checkerGuid, &loadError);
    Check(checker && checker->width == 2 && checker->height == 2 &&
          checker->sourceWidth == 4 && checker->sourceHeight == 4 &&
          checker->channels == 3 && !checker->sRGB && checker->pixels.size() == 12,
          "texture import applies sRGB, maxSize and preserves channels");
    Check(checker && !checker->fromCache, "first import is performed by the worker, not the cache");
    Check(checker && checker->revision == 1, "first successful import publishes revision 1");
    AssetMeta savedMeta;
    std::string metadataError;
    Check(AssetMeta::Load(AssetMeta::MetaPathFor(checkerPath), savedMeta, metadataError) &&
          savedMeta.texture.maxSize == 2 && !savedMeta.texture.sRGB &&
          savedMeta.texture.wrapU == TextureWrap::Clamp && savedMeta.guid == checkerGuid,
          "texture settings are persisted in the source .bxmeta");

    const fs::path cacheRoot = system.GetProject().GetCacheDir();
    fs::path checkerArtifact;
    if (checker)
        checkerArtifact = ImportCache::EntryPath(
            cacheRoot, checkerGuid,
            savedMeta.CacheKey(checker->contentHash));
    Check(checker && fs::exists(checkerArtifact),
          "successful import writes a cache-keyed .bximport artifact");

    auto checkerAgain = system.Load(checkerGuid);
    Check(checker && checkerAgain == checker, "repeated loads reuse the exact shared resource");
    Check(system.GetStats().resourceReuses >= 1, "resource reuse is counted");

    const uint64_t checkerHash = checker ? checker->contentHash : 0;
    const uint64_t hitsBefore = system.GetStats().cacheHits;
    system.CloseProject();
    Check(system.OpenProject(projectFile, error), "reopen project for cache validation");
    auto checkerFromCache = system.LoadTexture(checkerGuid, &loadError);
    Check(checkerFromCache && checkerFromCache->fromCache &&
          checkerFromCache->width == 2 && checkerFromCache->height == 2 &&
          checkerFromCache->contentHash == checkerHash,
          "reopened project loads the validated texture artifact from cache");
    Check(system.GetStats().cacheHits > hitsBefore, "cache hit is counted after reopen");

    system.CloseProject();
    Check(WriteText(checkerArtifact, "deliberately broken cache entry"),
          "corrupt cached artifact for recovery test");
    Check(system.OpenProject(projectFile, error), "reopen project with corrupt cache entry");
    auto repaired = system.LoadTexture(checkerGuid, &loadError);
    Check(repaired && !repaired->fromCache && repaired->width == 2 &&
          repaired->pixels.size() == 12,
          "corrupt cache entry falls back to reimport and recovers the resource");
    Check(fs::exists(checkerArtifact) && fs::file_size(checkerArtifact) > 64,
          "corrupt cache entry is replaced by a fresh artifact");
    system.CloseProject();
    Check(system.OpenProject(projectFile, error), "reopen after cache repair");
    auto thirdLoad = system.LoadTexture(checkerGuid, &loadError);
    Check(thirdLoad && thirdLoad->fromCache, "repaired artifact is used on the next open");
    if (thirdLoad) checker = thirdLoad;

    // --- Model import settings and cache ------------------------------------
    ModelImportSettings modelSettings;
    modelSettings.scale = 2.0f;
    modelSettings.generateTangents = false;
    Check(system.SetModelSettings(propGuid, modelSettings, error),
          "save model import settings: " + error);
    auto prop = system.LoadMesh(propGuid, &loadError);
    Check(prop && prop->model.Meshes.size() == 1 && !prop->model.Meshes.empty() &&
          prop->meshHandles.size() == 1 && prop->meshHandles[0] != kInvalidMesh,
          "model import produces geometry and a stable MeshLibrary handle");
    Check(prop && std::abs(prop->model.BoundsSize.x - 2.0f) < 0.001f &&
          std::abs(prop->model.BoundsSize.y - 2.0f) < 0.001f,
          "model uniform scale is applied to imported geometry and bounds");
    if (prop)
    {
        AssetMeta propMeta;
        Check(AssetMeta::Load(AssetMeta::MetaPathFor(propPath), propMeta, metadataError) &&
              propMeta.model.scale == 2.0f,
              "model import settings are persisted in .bxmeta");
        Check(fs::exists(ImportCache::EntryPath(cacheRoot, propGuid,
                                                propMeta.CacheKey(prop->contentHash))),
              "model import writes a cache-keyed artifact");
    }

    // --- Audio import settings and cache ------------------------------------
    AudioImportSettings audioSettings;
    audioSettings.gain = 0.5f;
    audioSettings.pitch = 1.0f;
    audioSettings.loop = true;
    audioSettings.stream = false;
    Check(system.SetAudioSettings(toneGuid, audioSettings, error),
          "save audio import settings: " + error);
    auto tone = system.LoadAudio(toneGuid, &loadError);
    Check(tone && tone->format == "WAV PCM" && tone->channels == 1 &&
          tone->sampleRate == 8000 && tone->frameCount == 800 &&
          std::abs(tone->durationSeconds - 0.1f) < 0.001f &&
          tone->settings.loop && tone->settings.gain == 0.5f,
          "WAV importer validates format, frame count, duration and settings");
    if (tone)
    {
        AssetMeta toneMeta;
        Check(AssetMeta::Load(AssetMeta::MetaPathFor(tonePath), toneMeta, metadataError) &&
              toneMeta.audio.loop && toneMeta.audio.gain == 0.5f &&
              fs::exists(ImportCache::EntryPath(cacheRoot, toneGuid,
                                                toneMeta.CacheKey(tone->contentHash))),
              "audio settings and artifact are persisted");
    }

    // --- Settings change triggers a reimport --------------------------------
    const uint64_t checkerRevision = checker ? checker->revision : 0;
    textureSettings.maxSize = 3;
    textureSettings.sRGB = true;
    const uint64_t reimportsBefore = system.GetStats().reimports;
    Check(system.SetTextureSettings(checkerGuid, textureSettings, error),
          "change texture import settings: " + error);
    auto resized = system.LoadTexture(checkerGuid, &loadError);
    Check(resized && resized->revision == checkerRevision + 1 &&
          resized->width == 3 && resized->height == 3 && resized->sRGB &&
          system.GetStats().reimports > reimportsBefore,
          "changed import settings trigger reimport and publish a new revision");

    // --- Dependencies: load order, dependents and cycle rejection -----------
    Check(system.SetDependencies(propGuid, {propTextureGuid}, error),
          "save GUID dependency model -> texture: " + error);
    const uint64_t propRevisionBeforeDep = prop ? prop->revision : 0;
    AssetCompletion dependencyCompletion;
    bool modelCallbackFired = false;
    system.RequestLoad(propGuid, [&](const AssetCompletion& completion) {
        if (completion.state == AssetState::Ready || completion.state == AssetState::Failed)
        {
            dependencyCompletion = completion;
            modelCallbackFired = true;
        }
    });
    Check(WaitUntil(system, [&]() {
        return modelCallbackFired && system.GetState(propGuid) == AssetState::Ready;
    }), "dependency chain reaches Ready");
    Check(dependencyCompletion.ok &&
          system.GetState(propTextureGuid) == AssetState::Ready &&
          system.Acquire(propTextureGuid) != nullptr,
          "model completion callback runs only after its texture dependency is Ready");
    auto propAfterDep = system.Acquire(propGuid);
    Check(propAfterDep && propAfterDep->revision > propRevisionBeforeDep &&
          !system.GetDependents(propTextureGuid).empty(),
          "dependency reload advances model revision and dependent index is populated");

    Check(system.SetDependencies(cycleAGuid, {cycleBGuid}, error),
          "save first edge of dependency cycle");
    const bool cycleRejected = !system.SetDependencies(cycleBGuid, {cycleAGuid}, error);
    Check(cycleRejected && error.find("cycle") != std::string::npos,
          "dependency cycle is rejected before modifying metadata");
    if (WaitForAsset(system, cycleAGuid))
        Check(system.GetState(cycleAGuid) == AssetState::Ready,
              "asset with a non-cyclic dependency still loads");

    // Missing dependency referenced by an externally edited sidecar.
    (void)system.LoadTexture(missingDepGuid, &loadError);
    AssetMeta missingMeta;
    Check(AssetMeta::Load(AssetMeta::MetaPathFor(missingDepPath), missingMeta, metadataError),
          "load asset metadata before injecting missing dependency");
    missingMeta.dependencies = {GenerateAssetGuid()};
    Check(missingMeta.Save(AssetMeta::MetaPathFor(missingDepPath), metadataError),
          "write a .bxmeta with an unknown dependency GUID");
    std::this_thread::sleep_for(35ms);
    system.Tick(1.1f);
    Check(WaitForAsset(system, missingDepGuid), "missing-dependency request finishes");
    AssetError missingError;
    Check(system.GetState(missingDepGuid) == AssetState::Failed &&
          system.GetLastError(missingDepGuid, missingError) &&
          missingError.code == "AIE_DEPENDENCY_MISSING" &&
          !missingError.message.empty() && !missingError.hint.empty(),
          "unknown dependency GUID produces a structured AIE_DEPENDENCY_MISSING error");
    missingMeta.dependencies.clear();
    Check(missingMeta.Save(AssetMeta::MetaPathFor(missingDepPath), metadataError),
          "remove the bad dependency from .bxmeta");
    std::this_thread::sleep_for(35ms);
    system.Tick(1.1f);
    Check(WaitForAsset(system, missingDepGuid) &&
          system.GetState(missingDepGuid) == AssetState::Ready &&
          system.Acquire(missingDepGuid) != nullptr,
          "fixing .bxmeta hot-reloads the asset from Failed back to Ready");

    // --- Asynchronous request deduplication and callbacks --------------------
    std::vector<std::shared_ptr<const IAssetResource>> asyncResources;
    int asyncCallbacks = 0;
    for (int i = 0; i < 3; ++i)
    {
        Check(system.RequestLoad(asyncGuid, [&](const AssetCompletion& completion) {
            if (completion.ok && completion.resource)
                asyncResources.push_back(completion.resource);
            ++asyncCallbacks;
        }), "enqueue asynchronous texture request " + std::to_string(i + 1));
    }
    Check(system.GetState(asyncGuid) == AssetState::Queued ||
          system.GetState(asyncGuid) == AssetState::WaitingDependencies,
          "RequestLoad returns before the worker finishes");
    Check(WaitUntil(system, [&]() {
        return asyncCallbacks == 3 && system.GetState(asyncGuid) == AssetState::Ready;
    }), "three coalesced requests complete through Tick");
    Check(asyncResources.size() == 3 &&
          asyncResources[0] == asyncResources[1] &&
          asyncResources[1] == asyncResources[2] &&
          asyncResources[0] == system.Acquire(asyncGuid),
          "coalesced requests receive the same shared texture instance");
    int immediateCallbacks = 0;
    system.RequestLoad(asyncGuid, [&](const AssetCompletion& completion) {
        immediateCallbacks += completion.ok ? 1 : 0;
    });
    Check(immediateCallbacks == 1, "ready resource callback reuses the loaded resource immediately");

    // Two settings changes while the first reimport is still in flight must
    // not publish the first artifact as if it had the final settings.
    TextureImportSettings queuedSettings;
    queuedSettings.maxSize = 1;
    queuedSettings.flipY = false;
    Check(system.SetTextureSettings(asyncGuid, queuedSettings, error),
          "queue a texture settings reimport");
    queuedSettings.maxSize = 2;
    Check(system.SetTextureSettings(asyncGuid, queuedSettings, error),
          "change texture settings again while reimport is in flight");
    auto racedTexture = system.LoadTexture(asyncGuid, &loadError);
    Check(racedTexture && racedTexture->width == 2 && racedTexture->height == 2 &&
          system.GetState(asyncGuid) == AssetState::Ready,
          "in-flight settings change triggers a follow-up import with the final settings");

    // --- Source hot reload and dependent invalidation ------------------------
    const auto asyncBefore = system.Acquire(asyncGuid);
    const uint64_t asyncRevisionBefore = asyncBefore ? asyncBefore->revision : 0;
    const uint64_t asyncHashBefore = asyncBefore ? asyncBefore->contentHash : 0;
    std::this_thread::sleep_for(40ms);
    Check(WriteBytes(asyncPath, MakeBmp(3, 3, 120)), "modify texture source on disk");
    std::this_thread::sleep_for(10ms);
    const uint64_t hotBefore = system.GetStats().hotReloads;
    system.Tick(1.1f);
    Check(WaitUntil(system, [&]() {
        auto current = system.Acquire(asyncGuid);
        return system.GetState(asyncGuid) == AssetState::Ready && current &&
               current->revision == asyncRevisionBefore + 1;
    }), "changed source file is detected and hot-reloaded");
    auto asyncAfter = system.Acquire(asyncGuid);
    Check(asyncAfter && asyncAfter != asyncBefore &&
          asyncAfter->contentHash != asyncHashBefore &&
          system.GetStats().hotReloads > hotBefore,
          "hot reload publishes a new resource revision and content hash");

    auto propTextureBefore = system.Acquire(propTextureGuid);
    auto propBeforeHot = system.Acquire(propGuid);
    const uint64_t depRevisionBefore = propTextureBefore ? propTextureBefore->revision : 0;
    const uint64_t modelRevisionBefore = propBeforeHot ? propBeforeHot->revision : 0;
    std::this_thread::sleep_for(40ms);
    Check(WriteBytes(propTexturePath, MakeBmp(2, 2, 150)), "modify texture used by a model");
    std::this_thread::sleep_for(10ms);
    system.Tick(1.1f);
    Check(WaitUntil(system, [&]() {
        auto dep = system.Acquire(propTextureGuid);
        auto model = system.Acquire(propGuid);
        return dep && model && dep->revision > depRevisionBefore &&
               model->revision > modelRevisionBefore &&
               system.GetState(propTextureGuid) == AssetState::Ready &&
               system.GetState(propGuid) == AssetState::Ready;
    }), "dependency hot reload cascades into a dependent model reimport");
    auto propTextureAfter = system.Acquire(propTextureGuid);
    auto propAfterHot = system.Acquire(propGuid);
    Check(propTextureAfter && propTextureBefore &&
          propTextureAfter->contentHash != propTextureBefore->contentHash &&
          propAfterHot && propBeforeHot && propAfterHot->revision > propBeforeHot->revision,
          "both dependency and dependent publish newer revisions after hot reload");

    // --- Clear asset errors and recovery ------------------------------------
    AssetError brokenError;
    Check(system.Load(brokenGuid, &brokenError) == nullptr &&
          brokenError.code == "AIE_TEXTURE_DECODE" &&
          brokenError.stage == "import.texture" &&
          brokenError.source == "resources/broken.png" &&
          !brokenError.message.empty() && !brokenError.hint.empty(),
          "broken texture reports code, stage, source, message and actionable hint");
    Check(system.GetState(brokenGuid) == AssetState::Failed &&
          !system.GetRecentErrors().empty(),
          "failed asset enters Failed state and diagnostic history");
    std::this_thread::sleep_for(40ms);
    Check(WriteBytes(brokenPath, MakeBmp(2, 2, 200)), "replace broken texture with a valid BMP");
    std::this_thread::sleep_for(10ms);
    system.Tick(1.1f);
    Check(WaitUntil(system, [&]() {
        return system.GetState(brokenGuid) == AssetState::Ready &&
               system.Acquire(brokenGuid) != nullptr;
    }), "fixing a broken source hot-reloads it to Ready");
    AssetError clearedError;
    Check(!system.GetLastError(brokenGuid, clearedError),
          "successful reimport clears the asset's active error");

    // Explicit reimport bypasses cache and works with the same pipeline.
    const uint64_t explicitBefore = system.GetStats().reimports;
    Check(system.Reimport(toneGuid, true), "explicit reimport bypasses the import cache");
    auto toneAgain = system.LoadAudio(toneGuid, &loadError);
    Check(toneAgain && !toneAgain->fromCache && toneAgain->revision >= 2 &&
          system.GetStats().reimports > explicitBefore,
          "bypassed reimport runs the worker and advances resource revision");

    // --- Project-level consistency checks -----------------------------------
    AssetStats finalStats = system.GetStats();
    Check(finalStats.cacheHits > 0 && finalStats.cacheMisses > 0 &&
          finalStats.reimports > 0 && finalStats.hotReloads > 0 &&
          finalStats.known >= 10,
          "pipeline counters reflect cache hits/misses, reimports and hot reloads");
    Check(!system.GetRecentErrors().empty(),
          "structured errors remain available for editor diagnostics");
    for (const AssetInfo& info : system.GetAssetInfos())
    {
        if (info.asset.guid == checkerGuid)
            Check(info.hasResource && info.revision >= 1 && info.width == 3 && info.height == 3,
                  "asset info exposes revision and imported texture dimensions");
        if (info.asset.guid == propGuid)
            Check(info.hasResource && !info.dependencies.empty() &&
                  info.dependencies[0] == propTextureGuid,
                  "asset info exposes GUID dependencies and model handle state");
    }
    Check(CacheFileCount(cacheRoot, checkerGuid) >= 1 &&
          CacheFileCount(cacheRoot, propGuid) >= 1 &&
          CacheFileCount(cacheRoot, toneGuid) >= 1,
          "texture, model and audio artifacts exist in the project cache");

    system.Shutdown();
    fs::remove_all(temp, ec);
    std::cout << (g_Failures == 0 ? "Asset pipeline self-test passed."
                                  : "Asset pipeline self-test FAILED: " +
                                    std::to_string(g_Failures) + " check(s).")
              << '\n';
    return g_Failures == 0;
}

} // namespace Binax
