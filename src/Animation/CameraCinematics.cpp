#include "Animation/CameraCinematics.h"

#include "Utils/AssetPaths.h"
#include "Utils/Log.h"
#include "Utils/Paths.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

namespace Binax
{
namespace
{
namespace fs = std::filesystem;
using nlohmann::json;

constexpr float kTimelineEpsilon = 1e-4f;
constexpr float kMinFrameDelta = 1e-6f;

std::string LowerAscii(std::string value)
{
    for (char& c : value)
    {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return value;
}

std::string TrimCopy(const std::string& value)
{
    size_t begin = 0;
    while (begin < value.size() &&
           std::isspace(static_cast<unsigned char>(value[begin])))
        ++begin;

    size_t end = value.size();
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(value[end - 1])))
        --end;
    return value.substr(begin, end - begin);
}

bool EndsWithIgnoreCase(const std::string& value, const std::string& suffix)
{
    if (value.size() < suffix.size())
        return false;
    return LowerAscii(value.substr(value.size() - suffix.size())) ==
           LowerAscii(suffix);
}

bool IsFinite(float value)
{
    return std::isfinite(value);
}

bool IsFiniteVec3(const glm::vec3& value)
{
    return IsFinite(value.x) && IsFinite(value.y) && IsFinite(value.z);
}

bool IsFiniteQuat(const glm::quat& value)
{
    return IsFinite(value.w) && IsFinite(value.x) &&
           IsFinite(value.y) && IsFinite(value.z);
}

glm::quat SafeNormalized(const glm::quat& value)
{
    if (!IsFiniteQuat(value))
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    const float lengthSquared = glm::dot(value, value);
    if (lengthSquared <= 1e-12f)
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    return glm::normalize(value);
}

bool ValidatePose(const CameraPose& pose, std::string* outError,
                  const std::string& prefix = {})
{
    auto fail = [&](const std::string& message)
    {
        if (outError)
            *outError = prefix + message;
        return false;
    };

    if (!IsFiniteVec3(pose.Position))
        return fail("camera position is not finite");
    if (!IsFiniteQuat(pose.Rotation))
        return fail("camera rotation is not finite");
    if (glm::dot(pose.Rotation, pose.Rotation) <= 1e-12f)
        return fail("camera rotation has zero length");
    if (!IsFinite(pose.FOV) || pose.FOV <= 0.0f || pose.FOV >= 180.0f)
        return fail("field of view must be in (0, 180) degrees");
    if (!IsFinite(pose.NearPlane) || pose.NearPlane <= 0.0f)
        return fail("near plane must be positive");
    if (!IsFinite(pose.FarPlane) || pose.FarPlane <= pose.NearPlane)
        return fail("far plane must be greater than the near plane");
    return true;
}

CameraPose NormalizedPose(const CameraPose& pose)
{
    CameraPose result = pose;
    result.Rotation = SafeNormalized(result.Rotation);
    return result;
}

bool WriteTextAtomic(const fs::path& path, const std::string& text,
                     std::string* outError)
{
    auto fail = [&](const std::string& message)
    {
        if (outError)
            *outError = message;
        return false;
    };

    std::error_code ec;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), ec);
    if (ec)
    {
        return fail("cannot create directory '" +
                    Paths::ToUtf8(path.parent_path()) + "': " + ec.message());
    }

    fs::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file.is_open())
            return fail("cannot open '" + Paths::ToUtf8(temporary) +
                        "' for writing");
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file.good())
        {
            file.close();
            std::error_code cleanup;
            fs::remove(temporary, cleanup);
            return fail("failed while writing '" + Paths::ToUtf8(temporary) +
                        "'");
        }
    }

    fs::remove(path, ec);
    if (ec)
    {
        fs::remove(temporary, ec);
        return fail("cannot replace '" + Paths::ToUtf8(path) + "': " +
                    ec.message());
    }
    ec.clear();
    fs::rename(temporary, path, ec);
    if (ec)
    {
        std::error_code cleanup;
        fs::remove(temporary, cleanup);
        return fail("cannot publish '" + Paths::ToUtf8(path) + "': " +
                    ec.message());
    }
    return true;
}

std::string AbsoluteNormalizedPath(const fs::path& path)
{
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec)
        absolute = path;
    return Paths::ToUtf8(absolute.lexically_normal());
}

std::string CinematicsDirectory()
{
    return Paths::Resolve(AssetFiles::kCinematicsDir);
}

bool IsCinematicExtension(const fs::path& path)
{
    return LowerAscii(Paths::ToUtf8(path.extension())) ==
           AssetFiles::kCinematicExt;
}

bool ReadFloat(const json& object, const char* key, float& out,
               std::string& error, const std::string& prefix)
{
    if (!object.contains(key) || !object[key].is_number())
    {
        error = prefix + "missing numeric '" + key + "'";
        return false;
    }
    out = object[key].get<float>();
    if (!IsFinite(out))
    {
        error = prefix + "'" + key + "' is not finite";
        return false;
    }
    return true;
}

bool ReadVector(const json& object, const char* key, size_t count,
                float* out, std::string& error, const std::string& prefix)
{
    if (!object.contains(key) || !object[key].is_array() ||
        object[key].size() != count)
    {
        error = prefix + "'" + key + "' must be an array of " +
                std::to_string(count) + " numbers";
        return false;
    }
    for (size_t i = 0; i < count; ++i)
    {
        if (!object[key][i].is_number())
        {
            error = prefix + "'" + key + "' contains a non-number";
            return false;
        }
        out[i] = object[key][i].get<float>();
        if (!IsFinite(out[i]))
        {
            error = prefix + "'" + key + "' contains a non-finite number";
            return false;
        }
    }
    return true;
}

bool SameTake(const CameraTake& a, const CameraTake& b)
{
    if (a.Name != b.Name || a.Duration != b.Duration ||
        a.Loop != b.Loop || a.Keyframes.size() != b.Keyframes.size())
        return false;

    for (size_t i = 0; i < a.Keyframes.size(); ++i)
    {
        const CameraKeyframe& ka = a.Keyframes[i];
        const CameraKeyframe& kb = b.Keyframes[i];
        if (ka.Time != kb.Time ||
            ka.Pose.Position != kb.Pose.Position ||
            ka.Pose.Rotation.w != kb.Pose.Rotation.w ||
            ka.Pose.Rotation.x != kb.Pose.Rotation.x ||
            ka.Pose.Rotation.y != kb.Pose.Rotation.y ||
            ka.Pose.Rotation.z != kb.Pose.Rotation.z ||
            ka.Pose.FOV != kb.Pose.FOV ||
            ka.Pose.NearPlane != kb.Pose.NearPlane ||
            ka.Pose.FarPlane != kb.Pose.FarPlane)
            return false;
    }
    return true;
}
} // namespace

bool CameraTake::Validate(std::string* outError) const
{
    auto fail = [&](const std::string& message)
    {
        if (outError)
            *outError = message;
        return false;
    };

    if (Keyframes.size() < 2)
        return fail("a camera take needs at least two keyframes");
    if (!IsFinite(Duration) || Duration <= 0.0f)
        return fail("duration must be a positive finite number");

    float previousTime = 0.0f;
    for (size_t i = 0; i < Keyframes.size(); ++i)
    {
        const CameraKeyframe& keyframe = Keyframes[i];
        const std::string prefix = "keyframe " + std::to_string(i) + ": ";
        if (!IsFinite(keyframe.Time))
            return fail(prefix + "time is not finite");
        if (i == 0)
        {
            if (std::abs(keyframe.Time) > kTimelineEpsilon)
                return fail("the first keyframe must start at time 0");
        }
        else if (keyframe.Time <= previousTime)
        {
            return fail("keyframe times must be strictly increasing");
        }
        if (!ValidatePose(keyframe.Pose, outError, prefix))
            return false;
        previousTime = keyframe.Time;
    }

    const float lastTime = Keyframes.back().Time;
    if (std::abs(lastTime - Duration) > kTimelineEpsilon)
    {
        return fail("duration must match the last keyframe time (expected " +
                    std::to_string(lastTime) + ", got " +
                    std::to_string(Duration) + ")");
    }

    if (outError)
        outError->clear();
    return true;
}

void CameraTake::Evaluate(float Time, CameraPose& outPose) const
{
    if (Keyframes.empty())
    {
        outPose = CameraPose{};
        return;
    }

    if (!IsFinite(Time) || Time <= Keyframes.front().Time)
    {
        outPose = NormalizedPose(Keyframes.front().Pose);
        return;
    }
    if (Time >= Keyframes.back().Time)
    {
        outPose = NormalizedPose(Keyframes.back().Pose);
        return;
    }

    const auto next = std::upper_bound(
        Keyframes.begin(), Keyframes.end(), Time,
        [](float value, const CameraKeyframe& keyframe)
        {
            return value < keyframe.Time;
        });
    if (next == Keyframes.begin())
    {
        outPose = NormalizedPose(Keyframes.front().Pose);
        return;
    }
    if (next == Keyframes.end())
    {
        outPose = NormalizedPose(Keyframes.back().Pose);
        return;
    }

    const CameraKeyframe& a = *(next - 1);
    const CameraKeyframe& b = *next;
    const float span = b.Time - a.Time;
    const float alpha = span > 0.0f
        ? std::clamp((Time - a.Time) / span, 0.0f, 1.0f)
        : 0.0f;

    const CameraPose& pa = a.Pose;
    const CameraPose& pb = b.Pose;
    outPose.Position = glm::mix(pa.Position, pb.Position, alpha);
    outPose.FOV = glm::mix(pa.FOV, pb.FOV, alpha);
    outPose.NearPlane = glm::mix(pa.NearPlane, pb.NearPlane, alpha);
    outPose.FarPlane = glm::mix(pa.FarPlane, pb.FarPlane, alpha);

    glm::quat qa = SafeNormalized(pa.Rotation);
    glm::quat qb = SafeNormalized(pb.Rotation);
    if (glm::dot(qa, qb) < 0.0f)
        qb = -qb;
    outPose.Rotation = SafeNormalized(glm::slerp(qa, qb, alpha));
}

bool CameraTake::SaveToFile(const std::string& filepath,
                            std::string* outError) const
{
    std::string validationError;
    if (!Validate(&validationError))
    {
        if (outError)
            *outError = validationError;
        return false;
    }
    if (filepath.empty())
    {
        if (outError)
            *outError = "file path is empty";
        return false;
    }

    json document;
    document["version"] = kVersion;
    document["name"] = Name;
    document["duration"] = Duration;
    document["loop"] = Loop;
    document["keyframes"] = json::array();
    for (const CameraKeyframe& keyframe : Keyframes)
    {
        const CameraPose pose = NormalizedPose(keyframe.Pose);
        json values;
        values["time"] = keyframe.Time;
        values["position"] =
            json::array({pose.Position.x, pose.Position.y, pose.Position.z});
        values["rotation"] = json::array(
            {pose.Rotation.w, pose.Rotation.x,
             pose.Rotation.y, pose.Rotation.z});
        values["fov"] = pose.FOV;
        values["near"] = pose.NearPlane;
        values["far"] = pose.FarPlane;
        document["keyframes"].push_back(std::move(values));
    }

    std::string text = document.dump(2);
    text += '\n';
    std::string error;
    if (!WriteTextAtomic(Paths::FromUtf8(filepath), text, &error))
    {
        if (outError)
            *outError = error;
        return false;
    }
    if (outError)
        outError->clear();
    return true;
}

bool CameraTake::LoadFromFile(const std::string& filepath, CameraTake& outTake,
                              std::string* outError)
{
    auto fail = [&](const std::string& message)
    {
        if (outError)
            *outError = "'" + filepath + "': " + message;
        return false;
    };

    if (filepath.empty())
        return fail("file path is empty");

    std::ifstream file(Paths::FromUtf8(filepath), std::ios::binary);
    if (!file.is_open())
        return fail("cannot open the camera take");

    json document;
    try
    {
        file >> document;
    }
    catch (const std::exception& exception)
    {
        return fail(std::string("JSON parse error: ") + exception.what());
    }
    if (!document.is_object())
        return fail("the root must be a JSON object");
    if (!document.contains("version") ||
        !document["version"].is_number_integer() ||
        document["version"].get<std::int64_t>() != kVersion)
    {
        return fail("unsupported .bxcine version (expected 1)");
    }

    CameraTake loaded;
    const fs::path sourcePath = Paths::FromUtf8(filepath);
    loaded.Name = Paths::ToUtf8(sourcePath.stem());
    if (document.contains("name"))
    {
        if (!document["name"].is_string())
            return fail("'name' must be a string");
        loaded.Name = document["name"].get<std::string>();
        if (loaded.Name.empty())
            loaded.Name = Paths::ToUtf8(sourcePath.stem());
    }

    if (!document.contains("duration") || !document["duration"].is_number())
        return fail("missing numeric 'duration'");
    loaded.Duration = document["duration"].get<float>();
    if (document.contains("loop"))
    {
        if (!document["loop"].is_boolean())
            return fail("'loop' must be a boolean");
        loaded.Loop = document["loop"].get<bool>();
    }
    if (!document.contains("keyframes") || !document["keyframes"].is_array())
        return fail("missing 'keyframes' array");

    for (size_t i = 0; i < document["keyframes"].size(); ++i)
    {
        const json& keyframeJson = document["keyframes"][i];
        const std::string prefix = "keyframe " + std::to_string(i) + ": ";
        if (!keyframeJson.is_object())
            return fail(prefix + "must be an object");

        CameraKeyframe keyframe;
        std::string parseError;
        if (!ReadFloat(keyframeJson, "time", keyframe.Time,
                       parseError, prefix))
            return fail(parseError);
        float position[3] = {};
        float rotation[4] = {};
        if (!ReadVector(keyframeJson, "position", 3, position,
                        parseError, prefix) ||
            !ReadVector(keyframeJson, "rotation", 4, rotation,
                        parseError, prefix))
            return fail(parseError);
        keyframe.Pose.Position = glm::vec3(position[0], position[1], position[2]);
        keyframe.Pose.Rotation =
            glm::quat(rotation[0], rotation[1], rotation[2], rotation[3]);
        if (!ReadFloat(keyframeJson, "fov", keyframe.Pose.FOV,
                       parseError, prefix) ||
            !ReadFloat(keyframeJson, "near", keyframe.Pose.NearPlane,
                       parseError, prefix) ||
            !ReadFloat(keyframeJson, "far", keyframe.Pose.FarPlane,
                       parseError, prefix))
            return fail(parseError);
        loaded.Keyframes.push_back(keyframe);
    }

    std::string validationError;
    if (!loaded.Validate(&validationError))
        return fail(validationError);

    outTake = std::move(loaded);
    if (outError)
        outError->clear();
    return true;
}

std::string SanitizeCameraTakeName(const std::string& Name)
{
    std::string result = TrimCopy(Name);
    if (EndsWithIgnoreCase(result, AssetFiles::kCinematicExt))
        result.erase(result.size() - std::char_traits<char>::length(
                                         AssetFiles::kCinematicExt));
    result = TrimCopy(result);

    for (char& c : result)
    {
        const unsigned char value = static_cast<unsigned char>(c);
        if (value < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' ||
            c == '/' || c == '\\' || c == '|' || c == '?' || c == '*')
        {
            c = '_';
        }
    }

    while (!result.empty() &&
           (result.back() == ' ' || result.back() == '.'))
        result.pop_back();
    while (!result.empty() && result.front() == ' ')
        result.erase(result.begin());
    if (result.empty())
        result = "Cinematic";

    // Windows reserved device names are valid path stems syntactically but
    // cannot be created as files.  Prefixing keeps the name portable.
    const std::string upper = [&]()
    {
        std::string value = result;
        for (char& c : value)
            c = static_cast<char>(
                std::toupper(static_cast<unsigned char>(c)));
        return value;
    }();
    bool reserved = upper == "CON" || upper == "PRN" || upper == "AUX" ||
                    upper == "NUL";
    if (!reserved && upper.size() == 4 && upper[3] >= '1' &&
        upper[3] <= '9')
    {
        reserved = upper.compare(0, 3, "COM") == 0 ||
                   upper.compare(0, 3, "LPT") == 0;
    }
    if (reserved)
        result.insert(result.begin(), '_');
    return result;
}

CameraDirector& CameraDirector::Get()
{
    static CameraDirector instance;
    return instance;
}

void CameraDirector::StartRecording(const CameraPose& Pose)
{
    m_State = PlaybackState::Idle;
    m_Take = CameraTake{};
    m_SourcePath.clear();
    m_Time = 0.0f;

    m_Draft = CameraTake{};
    m_Draft.Name = "New Take";
    m_Draft.Keyframes.push_back(CameraKeyframe{0.0f, Pose});
    m_Recording = true;
    m_RecordedSeconds = 0.0f;
}

bool CameraDirector::RecordFrame(float DeltaSeconds, const CameraPose& Pose)
{
    if (!m_Recording)
        return false;
    if (!IsFinite(DeltaSeconds) || DeltaSeconds < 0.0f)
        return false;
    if (!ValidatePose(Pose, nullptr))
        return false;

    // A zero-length frame is valid input (for example a paused frame) but must
    // not create a duplicate timestamp because keyframe times are strict.
    if (DeltaSeconds <= kMinFrameDelta)
        return true;

    const float nextTime = m_RecordedSeconds + DeltaSeconds;
    if (!IsFinite(nextTime) || nextTime <= m_RecordedSeconds)
        return false;
    if (!m_Draft.Keyframes.empty() &&
        nextTime <= m_Draft.Keyframes.back().Time)
        return false;

    m_Draft.Keyframes.push_back(
        CameraKeyframe{nextTime, NormalizedPose(Pose)});
    m_RecordedSeconds = nextTime;
    m_Draft.Duration = nextTime;
    return true;
}

bool CameraDirector::StopRecording(const CameraPose& Pose)
{
    if (!m_Recording)
        return false;
    m_Recording = false;

    if (ValidatePose(Pose, nullptr))
    {
        const CameraPose finalPose = NormalizedPose(Pose);
        if (m_Draft.Keyframes.empty())
        {
            m_Draft.Keyframes.push_back(
                CameraKeyframe{m_RecordedSeconds, finalPose});
        }
        else if (m_RecordedSeconds > m_Draft.Keyframes.back().Time)
        {
            m_Draft.Keyframes.push_back(
                CameraKeyframe{m_RecordedSeconds, finalPose});
        }
        else
        {
            m_Draft.Keyframes.back().Pose = finalPose;
        }
    }

    m_Draft.Duration =
        m_Draft.Keyframes.empty() ? 0.0f : m_Draft.Keyframes.back().Time;
    return m_Draft.Validate(nullptr);
}

void CameraDirector::CancelRecording()
{
    m_Recording = false;
    m_RecordedSeconds = 0.0f;
    m_Draft = CameraTake{};
}

bool CameraDirector::Play(const CameraTake& Take, bool Loop, bool Restart)
{
    // Copy first: Take may refer to m_Take or m_Draft, both of which are
    // modified below.
    CameraTake newTake = Take;
    std::string validationError;
    if (!newTake.Validate(&validationError))
    {
        BINAX_LOG_WARN("Cinematics: cannot play an invalid take: {}",
                       validationError);
        return false;
    }

    const bool active = (m_State == PlaybackState::Playing ||
                         m_State == PlaybackState::Paused);
    if (active && (&Take == &m_Take || SameTake(newTake, m_Take)) && !Restart)
        return true;

    if (m_Recording)
        CancelRecording();

    m_Take = std::move(newTake);
    m_SourcePath.clear();
    m_Loop = Loop;
    m_Time = 0.0f;
    m_State = PlaybackState::Playing;
    m_Take.Evaluate(m_Time, m_CurrentPose);
    return true;
}

bool CameraDirector::PlayFile(const std::string& NameOrPath, bool Loop,
                              bool Restart, std::string* outError)
{
    std::string resolved;
    if (!ResolveTakePath(NameOrPath, resolved, outError))
        return false;

    const bool active = (m_State == PlaybackState::Playing ||
                         m_State == PlaybackState::Paused);
    if (active && m_SourcePath == resolved && !Restart)
        return true;

    CameraTake loaded;
    std::string loadError;
    if (!CameraTake::LoadFromFile(resolved, loaded, &loadError))
    {
        if (outError)
            *outError = loadError;
        return false;
    }

    if (!Play(loaded, Loop, Restart))
    {
        if (outError)
            *outError = "camera take '" + resolved + "' is not playable";
        return false;
    }
    m_SourcePath = resolved;
    if (outError)
        outError->clear();
    return true;
}

void CameraDirector::Pause()
{
    if (m_State == PlaybackState::Playing)
        m_State = PlaybackState::Paused;
}

void CameraDirector::Resume()
{
    if (m_State == PlaybackState::Paused)
        m_State = PlaybackState::Playing;
}

void CameraDirector::Stop()
{
    m_State = PlaybackState::Idle;
    m_Take = CameraTake{};
    m_SourcePath.clear();
    m_Time = 0.0f;
}

void CameraDirector::Seek(float Seconds)
{
    if (m_State == PlaybackState::Idle || !IsFinite(Seconds) ||
        m_Take.Keyframes.empty())
        return;

    const float duration = m_Take.Duration;
    const float target = std::clamp(Seconds, 0.0f, duration);
    const float previous = m_Time;
    m_Time = target;
    m_Take.Evaluate(m_Time, m_CurrentPose);

    if (m_State == PlaybackState::Finished && target < duration)
        m_State = PlaybackState::Paused;
    else if (m_State == PlaybackState::Finished && target > previous)
    {
        // Seeking forward from a finished clip stays at its end.
        m_Time = duration;
    }
}

void CameraDirector::Update(float DeltaSeconds)
{
    if (m_State != PlaybackState::Playing)
        return;
    if (!IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f)
        return;

    const float duration = m_Take.Duration;
    if (!(duration > 0.0f))
    {
        m_State = PlaybackState::Finished;
        return;
    }

    float nextTime = m_Time + DeltaSeconds * m_Speed;
    if (!IsFinite(nextTime))
        nextTime = duration;

    if (m_Loop)
    {
        nextTime = std::fmod(nextTime, duration);
        if (nextTime < 0.0f)
            nextTime += duration;
    }
    else if (nextTime >= duration)
    {
        nextTime = duration;
        m_State = PlaybackState::Finished;
    }

    m_Time = nextTime;
    m_Take.Evaluate(m_Time, m_CurrentPose);
}

void CameraDirector::Reset()
{
    m_Recording = false;
    m_RecordedSeconds = 0.0f;
    m_Draft = CameraTake{};
    m_State = PlaybackState::Idle;
    m_Take = CameraTake{};
    m_SourcePath.clear();
    m_CurrentPose = CameraPose{};
    m_Time = 0.0f;
    m_Speed = 1.0f;
    m_Loop = false;
}

void CameraDirector::SetSpeed(float Speed)
{
    if (!IsFinite(Speed))
        return;
    m_Speed = std::clamp(Speed, kMinPlaybackSpeed, kMaxPlaybackSpeed);
}

bool CameraDirector::ResolveTakePath(const std::string& NameOrPath,
                                     std::string& outPath,
                                     std::string* outError)
{
    auto fail = [&](const std::string& message)
    {
        if (outError)
            *outError = message;
        return false;
    };

    std::string input = TrimCopy(NameOrPath);
    if (input.empty())
        return fail("camera take name is empty");
    std::replace(input.begin(), input.end(), '\\', '/');

    const fs::path cinematicsDir = Paths::FromUtf8(CinematicsDirectory());
    std::vector<fs::path> candidates;
    auto add = [&](const fs::path& path)
    {
        if (!path.empty())
            candidates.push_back(path);
    };

    const fs::path inputPath = Paths::FromUtf8(input);
    const bool explicitFile = inputPath.is_absolute() ||
                              input.find('/') != std::string::npos ||
                              IsCinematicExtension(inputPath);
    if (explicitFile)
    {
        if (inputPath.is_absolute())
            add(inputPath);
        else
        {
            add(Paths::FromUtf8(Paths::Resolve(input)));
            add(cinematicsDir / inputPath);
        }
        if (!IsCinematicExtension(inputPath))
        {
            fs::path withExtension = inputPath;
            withExtension += AssetFiles::kCinematicExt;
            if (inputPath.is_absolute())
                add(withExtension);
            else
            {
                add(Paths::FromUtf8(
                    Paths::Resolve(Paths::ToUtf8(withExtension))));
                add(cinematicsDir / withExtension);
            }
        }
    }

    if (input.find('/') == std::string::npos)
    {
        const std::string stem = SanitizeCameraTakeName(input);
        add(cinematicsDir / (stem + AssetFiles::kCinematicExt));
        // Also accept a bare filename that points at an existing file outside
        // the standard cinematics directory.
        if (explicitFile)
            add(Paths::FromUtf8(Paths::Resolve(input)));
    }

    std::error_code ec;
    for (const fs::path& candidate : candidates)
    {
        if (fs::is_regular_file(candidate, ec) && !ec)
        {
            outPath = AbsoluteNormalizedPath(candidate);
            if (outError)
                outError->clear();
            return true;
        }
    }
    return fail("camera take '" + input + "' was not found in '" +
                Paths::ToUtf8(cinematicsDir) + "'");
}

std::vector<std::string> CameraDirector::ListTakeFiles()
{
    std::vector<std::string> files;
    std::error_code ec;
    const fs::path directory = Paths::FromUtf8(CinematicsDirectory());
    if (!fs::is_directory(directory, ec) || ec)
        return files;

    fs::directory_iterator iterator(
        directory, fs::directory_options::skip_permission_denied, ec);
    const fs::directory_iterator end;
    while (!ec && iterator != end)
    {
        std::error_code entryError;
        if (iterator->is_regular_file(entryError) && !entryError &&
            IsCinematicExtension(iterator->path()))
        {
            files.push_back(AbsoluteNormalizedPath(iterator->path()));
        }
        iterator.increment(ec);
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace Binax
