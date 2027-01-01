#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Binax {

struct CameraPose
{
    glm::vec3 Position{0.0f, 0.0f, 3.0f};
    glm::quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
    float FOV = 45.0f;
    float NearPlane = 0.1f;
    float FarPlane = 100.0f;
};

struct CameraKeyframe
{
    float Time = 0.0f;
    CameraPose Pose;
};

// Self-contained cinematic camera animation (.bxcine, JSON v1).
//
// A take is a sequence of complete camera poses.  Position, FOV and clipping
// planes interpolate linearly; rotation interpolates along the shortest
// quaternion arc.  The timeline starts at 0 and the last key ends at Duration.
struct CameraTake
{
    static constexpr int kVersion = 1;

    std::string Name;
    float Duration = 0.0f;
    bool Loop = false;
    std::vector<CameraKeyframe> Keyframes;

    // Checks the timeline invariants and rejects non-finite poses.  On failure
    // outError receives a human-readable reason.
    bool Validate(std::string* outError = nullptr) const;

    // Evaluates the pose at Time seconds.  Times outside the clip are clamped
    // to its first/last pose (looping is handled by CameraDirector).
    void Evaluate(float Time, CameraPose& outPose) const;

    bool SaveToFile(const std::string& filepath,
                    std::string* outError = nullptr) const;
    static bool LoadFromFile(const std::string& filepath, CameraTake& outTake,
                             std::string* outError = nullptr);
};

// Produces a safe, non-empty file stem for a take.  Invalid path characters
// are replaced, a trailing .bxcine is removed and surrounding whitespace is
// trimmed.  The input is left unchanged.
std::string SanitizeCameraTakeName(const std::string& Name);

// Records the editor camera and plays camera takes.  The director only owns
// the timeline and the current pose; applying that pose to an editor/player
// camera and rendering it is the caller's job.
class CameraDirector
{
public:
    enum class PlaybackState
    {
        Idle,
        Playing,
        Paused,
        Finished
    };

    static CameraDirector& Get();

    // Playback speed accepted by SetSpeed.  Values outside this range are
    // clamped, so playback can never stall at zero or go backwards.
    static constexpr float kMinPlaybackSpeed = 0.05f;
    static constexpr float kMaxPlaybackSpeed = 20.0f;

    // --- Recording ---------------------------------------------------------
    // Starts a new draft at Pose.  Any active playback is stopped first.
    void StartRecording(const CameraPose& Pose);
    // Appends the pose at the next timestamp.  Call once per frame after the
    // camera has been updated.  Non-positive deltas leave the timeline
    // unchanged; invalid poses/deltas return false and do not advance time.
    bool RecordFrame(float DeltaSeconds, const CameraPose& Pose);
    // Finishes the draft and returns true when it contains a playable clip.
    // The final pose is placed at the current recording timestamp.  The draft
    // stays available through GetDraftRecording() for saving even when it is
    // not playable (for example after stopping without recording a frame).
    bool StopRecording(const CameraPose& Pose);
    void CancelRecording();

    bool IsRecording() const { return m_Recording; }
    float GetRecordingTime() const { return m_RecordedSeconds; }
    uint32_t GetRecordingKeyCount() const
    {
        return static_cast<uint32_t>(m_Draft.Keyframes.size());
    }
    const CameraTake& GetDraftRecording() const { return m_Draft; }

    // --- Playback ----------------------------------------------------------
    // Loop and Restart default to false; the Loop argument controls playback
    // (CameraTake::Loop is serialized authoring metadata).  Playback restarts
    // after a completed non-looping take.  Calling Play for the same take while
    // it is playing/paused is a no-op unless Restart is true.  An in-progress
    // recording is cancelled before a valid take starts.
    bool Play(const CameraTake& Take, bool Loop = false, bool Restart = false);
    // Name resolution: "Intro" and "Assets/Cinematics/Intro.bxcine" both find
    // <project>/Assets/Cinematics/Intro.bxcine.  An existing explicit path is
    // also accepted.
    bool PlayFile(const std::string& NameOrPath, bool Loop = false,
                  bool Restart = false, std::string* outError = nullptr);
    void Pause();
    void Resume();
    // Releases the camera at its current pose.  The take is unloaded.
    void Stop();
    // Scrubs to a timestamp in seconds.  Scrubbing back from a finished clip
    // pauses it; scrubbing while playing keeps playing.
    void Seek(float Seconds);
    // Advances an active playback.  Call once per frame before applying
    // GetCurrentPose().
    void Update(float DeltaSeconds);

    // Stops playback and recording and drops the in-memory take/draft.
    void Reset();

    bool IsDriving() const
    {
        return m_State == PlaybackState::Playing ||
               m_State == PlaybackState::Paused;
    }
    bool IsPlaying() const { return m_State == PlaybackState::Playing; }
    bool IsPaused() const { return m_State == PlaybackState::Paused; }
    bool IsFinished() const { return m_State == PlaybackState::Finished; }
    PlaybackState GetState() const { return m_State; }

    float GetTime() const { return m_Time; }
    float GetDuration() const { return m_Take.Duration; }
    float GetSpeed() const { return m_Speed; }
    // Playback speed is clamped to a positive range; 0 is not accepted.
    void SetSpeed(float Speed);
    bool IsLooping() const { return m_Loop; }
    void SetLooping(bool Loop) { m_Loop = Loop; }
    const CameraPose& GetCurrentPose() const { return m_CurrentPose; }
    const CameraTake& GetCurrentTake() const { return m_Take; }
    const std::string& GetTakeName() const { return m_Take.Name; }
    const std::string& GetSourcePath() const { return m_SourcePath; }

    // Resolves a take name/path to an existing .bxcine file.
    static bool ResolveTakePath(const std::string& NameOrPath,
                                std::string& outPath,
                                std::string* outError = nullptr);
    // Sorted absolute paths of all .bxcine files in Assets/Cinematics.
    static std::vector<std::string> ListTakeFiles();

private:
    CameraDirector() = default;

    // --- Recording state ---------------------------------------------------
    bool m_Recording = false;
    float m_RecordedSeconds = 0.0f;
    CameraTake m_Draft;

    // --- Playback state ----------------------------------------------------
    PlaybackState m_State = PlaybackState::Idle;
    CameraTake m_Take;
    std::string m_SourcePath;
    CameraPose m_CurrentPose;
    float m_Time = 0.0f;
    float m_Speed = 1.0f;
    bool m_Loop = false;
};

} // namespace Binax
