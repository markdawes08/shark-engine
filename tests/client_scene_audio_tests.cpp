#include <shark/client/scene_audio.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <utility>

namespace {
using namespace shark;
using namespace shark::client;
template <typename T> T take(Result<T> result) {
    if (!result)
        FAIL(result.error().context.operation << " " << result.error().message);
    return std::move(result).value();
}
template <typename T> T id(unsigned value) {
    std::string text = "00000000-0000-4000-8000-000000000000";
    text[34] = "0123456789abcdef"[value / 16];
    text[35] = "0123456789abcdef"[value % 16];
    return T{take(StableId::parse(text))};
}
SceneRevision revision(const Scene& scene) {
    const auto stats = take(scene.stats());
    return {stats.instance, stats.revision};
}
struct Fixture {
    std::unique_ptr<Scene> scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(1)}));
    std::unique_ptr<SceneAudio> audio = take(SceneAudio::create());
    AudioSource source{id<AssetId>(1), .5, true, true, 1., 9., true, true};
    std::array<SceneAudioClip, 1> clips{
        {{source.clip, take(AudioSound::load(take(prepare_audio_clip({48000, 1, {1.F}}))))}}};
    EntityHandle listener = take(scene->create_entity({id<AuthoredEntityId>(1)}));
    EntityHandle actor = take(scene->create_entity({id<AuthoredEntityId>(2)}));

    Fixture() {
        take(scene->set_audio_source(actor, source));
        take(scene->set_audio_listener(listener, AudioListener{}));
    }
    void update(const RenderOrigin& origin = {}) {
        take(audio->update(*scene, revision(*scene), clips, origin));
    }
    void check(float expected) {
        std::array<float, 4> output{};
        REQUIRE(audio->render(output) == AudioRenderStatus::ok);
        CHECK(output == std::array{expected, expected, expected, expected});
    }
};
} // namespace

TEST_CASE("Scene audio uses composed 3D positions and a checked common origin", "[scene-audio]") {
    Fixture f;
    auto& scene = *f.scene;
    const auto parent = take(scene.create_entity({id<AuthoredEntityId>(3)}));
    take(scene.set_transform(parent, Transform{{100003, 0, 0}}));
    take(scene.reparent(f.actor, parent, ReparentMode::keep_local));
    take(scene.set_transform(f.actor, Transform{{0, 0, 4}}));
    take(scene.set_transform(f.listener, Transform{{100000, 0, 0}}));
    RenderOrigin frame{{100000, 0, 0}, 1, WorldPosition{id<WorldId>(1), {2000000000, 0, 0}, {}}};
    const auto before = revision(scene);
    f.update(frame);
    REQUIRE(f.audio->frame().listener == f.listener);
    const auto voice = *f.audio->frame().sources.front().voice;
    f.check(.25F); // sqrt(3^2 + 4^2) = 5. Half gain at the midpoint.
    CHECK(revision(scene) == before);
    frame.scene_local_offset.x -= 1024;
    CHECK_FALSE(f.audio->update(scene, before, f.clips, frame));
    ++frame.generation;
    f.update(frame);
    CHECK(f.audio->frame().sources.front().voice == voice);
    f.check(.25F);
    take(scene.set_transform(f.actor, Transform{{-3, 1, 0}}));
    CHECK_FALSE(f.audio->update(scene, before, f.clips, frame));
    f.update(frame);
    f.check(.5F);
    take(scene.set_transform(f.actor, Transform{{-3, 9, 0}}));
    f.update(frame);
    f.check(0.F);
    take(scene.set_transform(f.actor, Transform{{-3, 65537, 0}}));
    CHECK_FALSE(f.audio->update(scene, revision(scene), f.clips, frame));
    CHECK(f.audio->frame().sources.front().voice == voice);
}

TEST_CASE("Listener conflicts and unresolved assets preserve the previous audio frame",
          "[scene-audio]") {
    Fixture f;
    f.update();
    f.check(.5F);
    const auto before = f.audio->frame().revision;
    take(f.scene->set_audio_listener(f.actor, AudioListener{}));
    CHECK_FALSE(f.audio->update(*f.scene, revision(*f.scene), f.clips));
    CHECK(f.audio->frame().revision == before);
    f.check(.5F);
    take(f.scene->set_audio_listener(f.actor, AudioListener{false}));
    take(f.scene->set_audio_listener(f.listener, std::nullopt));
    CHECK_FALSE(f.audio->update(*f.scene, revision(*f.scene), {}));
    CHECK_FALSE(f.audio->update(*f.scene, revision(*f.scene), std::array{f.clips[0], f.clips[0]}));
    f.update();
    f.check(0.F);
    f.source.spatial = false;
    take(f.scene->set_audio_source(f.actor, f.source));
    f.update();
    f.check(.5F);
    f.source.enabled = false;
    take(f.scene->set_audio_source(f.actor, f.source));
    f.update();
    CHECK(f.audio->frame().sources.empty());
    f.check(0.F);
}

TEST_CASE("Scene audio starts once, fences generations and retires removed sources",
          "[scene-audio]") {
    Fixture f;
    f.source.looping = false;
    take(f.scene->set_audio_source(f.actor, f.source));
    f.update();
    std::array<float, 2> output{};
    REQUIRE(f.audio->render(output) == AudioRenderStatus::ok);
    CHECK(output[0] == .5F);
    f.update();
    f.check(0.F);
    CHECK_FALSE(f.audio->frame().sources.front().voice);
    take(f.audio->update(*f.scene, revision(*f.scene), f.clips, {}, std::array{f.actor}));
    const auto first = *f.audio->frame().sources.front().voice;
    take(f.scene->destroy_entity(f.actor));
    auto fresh = take(f.scene->create_entity({id<AuthoredEntityId>(2)}));
    f.source.play_on_start = false;
    f.source.looping = true;
    take(f.scene->set_audio_source(fresh, f.source));
    CHECK_FALSE(f.audio->update(*f.scene, revision(*f.scene), f.clips, {}, std::array{f.actor}));
    f.update();
    f.check(0.F);
    CHECK(take(f.audio->status(first)).state == AudioVoiceState::stopped);
    take(f.audio->update(*f.scene, revision(*f.scene), f.clips, {}, std::array{fresh}));
    f.check(.5F);
    const std::weak_ptr<const AudioSound> lease = f.clips[0].sound;
    f.clips[0].sound.reset();
    take(f.scene->set_audio_source(fresh, std::nullopt));
    take(f.audio->update(*f.scene, revision(*f.scene), {}));
    f.check(0.F);
    take(f.audio->update(*f.scene, revision(*f.scene), {}));
    CHECK(lease.expired());
    take(f.scene->close());
    take(f.audio->close());
    CHECK(f.audio->render(output) == AudioRenderStatus::closed);
    CHECK(output[0] == 0.F);
}

TEST_CASE("Scene audio rejects a whole gain and loop update when only one command fits",
          "[scene-audio]") {
    Fixture f;
    f.update();
    f.check(.5F);
    for (std::size_t i = 0; i < audio_mixer_maximum_commands - 1; ++i) {
        f.source.volume = i % 2 == 0 ? .25 : .5;
        take(f.scene->set_audio_source(f.actor, f.source));
        f.update();
    }
    const auto before = f.audio->frame().revision;
    f.source.volume = 1.;
    f.source.looping = false;
    take(f.scene->set_audio_source(f.actor, f.source));
    CHECK_FALSE(f.audio->update(*f.scene, revision(*f.scene), f.clips));
    CHECK(f.audio->frame().revision == before);
    f.check(.25F);
    f.update();
    std::array<float, 4> output{};
    REQUIRE(f.audio->render(output) == AudioRenderStatus::ok);
    CHECK(output == std::array{1.F, 1.F, 0.F, 0.F});
}

TEST_CASE("A saturated audio pool drains old voices before starting replacements",
          "[scene-audio]") {
    Fixture f;
    for (unsigned i = 3; i <= 33; ++i) {
        EntitySeed seed{id<AuthoredEntityId>(i)};
        seed.audio_source = f.source;
        take(f.scene->create_entity(seed));
    }
    f.update();
    f.check(1.F);
    take(f.scene->set_audio_source(f.listener, f.source));
    CHECK_FALSE(f.audio->update(*f.scene, revision(*f.scene), f.clips));
    take(f.scene->set_audio_source(f.actor, std::nullopt));
    f.update();
    CHECK(f.audio->frame().sources.front().pending_start);
    f.check(1.F);
    f.update();
    CHECK(f.audio->frame().sources.front().voice.has_value());
    CHECK_FALSE(f.audio->frame().sources.front().pending_start);
    f.check(1.F);
    const std::weak_ptr<const AudioSound> lease = f.clips[0].sound;
    f.clips[0].sound.reset();
    take(f.audio->close());
    CHECK(lease.expired());
}
