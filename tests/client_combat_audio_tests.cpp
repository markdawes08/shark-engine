#include <shark/client/combat_audio.hpp>
#include <shark/net/movement_prediction.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <limits>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::net;

template <typename T> T take(Result<T> result) {
    if (!result)
        FAIL(result.error().context.operation << " " << result.error().message);
    return std::move(result).value();
}

struct Recipient {
    StableId id = take(StableId::parse("24e00000-0000-4000-8000-000000000001"));
    CombatTargetId target{take(StableId::parse("24e00000-0000-4000-8000-000000000002"))};
    SessionSnapshot session{SessionId{id}, AccountId{id}, CharacterId{id}, 1, 1, true, true};
    CombatState state{session.session,
                      1,
                      CombatStreamId{id},
                      0,
                      CombatTargetId{id},
                      100,
                      0,
                      0,
                      MovementState{session.session, 1, MovementStreamId{id}, 0, 0, {}, {}},
                      {},
                      {}};

    void advance(std::uint64_t tick) {
        state.completed_tick = tick;
        state.movement->completed_tick = tick;
    }
    void strike(std::uint64_t sequence) {
        if (state.outcomes.size() == combat_maximum_outcomes)
            state.outcomes.erase(state.outcomes.begin());
        state.outcomes.push_back(
            {sequence, target, CombatActionKind::strike, CombatOutcome::hit, 10});
    }
};

CombatSound pulse(float level, float volume = 1.F) {
    auto pcm = take(prepare_audio_clip({48000, 1, {level}, AudioLoop{0, 1}}));
    return {take(AudioSound::load(pcm)), volume};
}

void expect_pulse(CombatAudio& audio, float expected) {
    std::array<float, 4> output{};
    REQUIRE(audio.render(output) == AudioRenderStatus::ok);
    CHECK(output == std::array{expected, expected, 0.F, 0.F});
}
} // namespace

TEST_CASE("Committed outcomes select local one-shots once across late delivery and correction",
          "[combat-audio]") {
    Recipient r;
    r.advance(10);
    r.strike(1);
    CombatSounds sounds{pulse(.5F, .5F), pulse(-.125F), pulse(.5F)};
    auto audio = take(CombatAudio::create(r.session, r.state, sounds));
    auto prediction = take(MovementPredictor::create(r.session, *r.state.movement));
    const auto baseline = r.state;
    expect_pulse(*audio, 0.F);

    // One later snapshot carries four new outcomes and some retained history.
    r.advance(60);
    r.strike(2);
    r.state.outcomes.push_back({3, r.target, CombatActionKind::strike, CombatOutcome::blocked, 0});
    r.state.outcomes.push_back(
        {4, r.target, CombatActionKind::interact, CombatOutcome::interacted, 0});
    r.state.outcomes.push_back({5, r.target, CombatActionKind::projectile, CombatOutcome::hit, 15});
    const auto received = take(decode_combat_reply(take(encode_combat_reply(r.state))));
    const auto update = take(audio->apply(received));
    REQUIRE(update.combat.effects.size() == 4);
    CHECK(update.combat.effects.front().action_sequence == 2);
    CHECK(update.queued == 3);
    CHECK(update.dropped == 0);
    CHECK_FALSE(update.first_error);
    CHECK(take(audio->apply(received)).combat.status == CombatClientApplyResult::duplicate);
    CHECK_FALSE(audio->apply(baseline));
    expect_pulse(*audio, .625F);

    r.advance(61);
    r.state.movement->position.x = 4;
    CHECK(take(prediction->apply(*r.state.movement)) == PredictionCorrectionResult::applied);
    CHECK(take(audio->apply(r.state)).queued == 0);
    CHECK(take(prediction->apply(*r.state.movement)) == PredictionCorrectionResult::duplicate);
    CHECK(take(audio->combat().snapshot()).state == r.state);
    expect_pulse(*audio, 0.F);
}

TEST_CASE("Gaps, rejection and explicit baselines never turn retained outcomes into sounds",
          "[combat-audio]") {
    Recipient r;
    auto audio = take(CombatAudio::create(r.session, r.state, {pulse(.25F)}));
    r.advance(20);
    r.strike(3);
    CHECK(take(audio->apply(r.state)).combat.status == CombatClientApplyResult::resync_required);
    r.advance(30);
    r.strike(4);
    CHECK(take(audio->apply(r.state)).queued == 0);
    CHECK(take(audio->resynchronize(r.state)).effects.empty());
    expect_pulse(*audio, 0.F);

    r.advance(40);
    r.strike(5);
    const auto fresh = take(audio->apply(r.state));
    CHECK(fresh.combat.gap == CombatOutcomeGap{1, 3});
    CHECK(fresh.queued == 1);
    expect_pulse(*audio, .25F);

    CHECK(take(audio->apply(CombatRejected{})).combat.status == CombatClientApplyResult::rejected);
    r.advance(50);
    r.strike(6);
    CHECK(take(audio->apply(r.state)).queued == 0);
    CHECK(take(audio->resynchronize(r.state)).status == CombatClientApplyResult::resynchronized);
    r.advance(60);
    r.state.outcomes.push_back(
        {7, r.target, CombatActionKind::interact, CombatOutcome::interacted, 0});
    const auto unmapped = take(audio->apply(r.state));
    CHECK(unmapped.combat.effects.size() == 1);
    CHECK(unmapped.queued == 0);
    CHECK(unmapped.dropped == 0);
    expect_pulse(*audio, 0.F);
}

TEST_CASE("Reconnect retires pending sound and permits reused sequences only on the new binding",
          "[combat-audio]") {
    Recipient old;
    CombatSounds sounds{pulse(.25F)};
    sounds.strike_hit.volume = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(CombatAudio::create(old.session, old.state, sounds));
    sounds.strike_hit.volume = 1.F;
    std::weak_ptr<const AudioSound> clip = sounds.strike_hit.sound;
    auto prior = take(CombatAudio::create(old.session, old.state, std::move(sounds)));
    old.advance(10);
    old.strike(1);
    CHECK(take(prior->apply(old.state)).queued == 1);

    Recipient next;
    next.session.session = next.state.session = next.state.movement->session =
        SessionId{next.target.value()};
    next.session.ownership_epoch = next.state.ownership_epoch =
        next.state.movement->ownership_epoch = 2;
    next.state.stream = CombatStreamId{next.target.value()};
    next.state.movement->stream = MovementStreamId{next.target.value()};
    next.state.self = next.target;
    next.target = old.state.self;
    next.advance(11);
    CHECK_FALSE(prior->apply(next.state));
    auto current = take(CombatAudio::create(next.session, next.state, {pulse(.5F)}));
    REQUIRE(prior->close());
    CHECK(clip.expired());
    CHECK_FALSE(prior->apply(old.state));
    CHECK_FALSE(prior->resynchronize(old.state));
    std::array<float, 2> output{1.F, 1.F};
    CHECK(prior->render(output) == AudioRenderStatus::closed);
    CHECK(output == std::array{0.F, 0.F});
    CHECK_FALSE(current->apply(old.state));
    next.advance(21);
    next.strike(1);
    CHECK(take(current->apply(next.state)).queued == 1);
    expect_pulse(*current, .5F);
}

TEST_CASE("Full combat mixer drops only excess starts without replaying or rejecting combat",
          "[combat-audio]") {
    Recipient r;
    auto audio = take(CombatAudio::create(r.session, r.state, {pulse(1.F / 64.F)}));
    for (std::uint64_t i = 1; i < audio_mixer_maximum_voices; ++i) {
        r.advance(i * 10);
        r.strike(i);
        REQUIRE(take(audio->apply(r.state)).queued == 1);
    }
    r.advance(340);
    r.strike(32);
    r.strike(33);
    r.strike(34);
    const auto full = take(audio->apply(r.state));
    CHECK(full.combat.effects.size() == 3);
    CHECK(full.queued == 1);
    CHECK(full.dropped == 2);
    REQUIRE(full.first_error);
    CHECK(full.first_error->code == ErrorCode::conflict);
    CHECK(take(audio->combat().snapshot()).outcome_watermark == 34);
    expect_pulse(*audio, .5F);
    CHECK(take(audio->apply(r.state)).queued == 0);
    expect_pulse(*audio, 0.F);
    r.advance(350);
    r.strike(35);
    CHECK(take(audio->apply(r.state)).queued == 1);
    expect_pulse(*audio, 1.F / 64.F);
}
