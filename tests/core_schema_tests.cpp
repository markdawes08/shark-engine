#include <shark/scene.hpp>
#include <shark/schema.hpp>

#include "scene_edit_access.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using shark::ComponentSchemaId;
using shark::PropertyId;
using Triple = std::array<double, 3>;
using QuaternionArray = std::array<double, 4>;

shark::PropertySchema property(const ComponentSchemaId component, const PropertyId id) {
    auto result = shark::property_schema(component, id);
    REQUIRE(result);
    return std::move(result).value();
}

template <typename T>
void schema_failure(const shark::Result<T>& result, const std::string& operation) {
    REQUIRE_FALSE(result);
    CHECK(result.error().code == shark::ErrorCode::invalid_argument);
    CHECK(result.error().context.operation == operation);
}

void name_agrees(const shark::Name& name) {
    const auto direct = shark::validate_name(name);
    const auto schema = shark::validate_component(ComponentSchemaId::name, 1, name);
    REQUIRE(schema.has_value() == direct.has_value());
    if (direct) {
        REQUIRE(std::holds_alternative<shark::Name>(schema.value()));
        CHECK(std::get<shark::Name>(schema.value()) == name);
    } else {
        CHECK(schema.error().code == direct.error().code);
        CHECK(schema.error().message == direct.error().message);
        CHECK(schema.error().context.operation == direct.error().context.operation);
    }
}

void transform_agrees(const shark::Transform& transform) {
    const auto direct = shark::canonicalize_transform(transform);
    const auto schema = shark::validate_component(ComponentSchemaId::transform, 1, transform);
    REQUIRE(schema.has_value() == direct.has_value());
    if (direct) {
        REQUIRE(std::holds_alternative<shark::Transform>(schema.value()));
        CHECK(std::get<shark::Transform>(schema.value()) == direct.value());
    } else {
        CHECK(schema.error().code == direct.error().code);
        CHECK(schema.error().message == direct.error().message);
        CHECK(schema.error().context.operation == direct.error().context.operation);
    }
}

shark::StableId fixed_id(const std::string& text) {
    auto result = shark::StableId::parse(text);
    REQUIRE(result);
    return result.value();
}

std::unique_ptr<shark::Scene> scene() {
    auto result = shark::Scene::create(shark::AuthoredSceneScope{
        shark::SceneId{fixed_id("00000000-0000-4000-8000-000000000001")}});
    REQUIRE(result);
    return std::move(result).value();
}

shark::EntitySeed seed() {
    return {shark::AuthoredEntityId{fixed_id("00000000-0000-4000-8000-000000000002")},
            std::nullopt,
            {},
            {},
            std::nullopt};
}

} // namespace

TEST_CASE("schema catalog publishes stable required component and typed property identities",
          "[schema]") {
    const auto catalog = shark::component_schemas();
    REQUIRE(catalog.size() == 8);
    CHECK(catalog[4].stable_id == "shark.rigid_body");
    CHECK(catalog[4].properties.size() == 11);
    CHECK(catalog[5].stable_id == "shark.script");
    CHECK(catalog[5].properties.size() == 2);
    CHECK(catalog[6].stable_id == "shark.audio_source");
    CHECK(catalog[6].properties.size() == 8);
    CHECK(catalog[7].stable_id == "shark.audio_listener");
    CHECK(catalog[7].properties.size() == 1);
    CHECK(catalog[0].id == ComponentSchemaId::name);
    CHECK(catalog[0].stable_id == "shark.name");
    CHECK(catalog[0].display_name == "Name");
    CHECK(catalog[1].id == ComponentSchemaId::transform);
    CHECK(catalog[1].stable_id == "shark.transform");
    CHECK(catalog[1].display_name == "Transform");
    CHECK(static_cast<std::uint32_t>(catalog[0].id) == 1);
    CHECK(static_cast<std::uint32_t>(catalog[1].id) == 2);
    CHECK(shark::component_schema_version == 1);
    for (const auto& component : catalog) {
        CHECK(component.version == 1);
        const bool mandatory =
            component.id == ComponentSchemaId::name || component.id == ComponentSchemaId::transform;
        CHECK(component.required == mandatory);
        CHECK(component.removable == !mandatory);
        const auto lookup = shark::component_schema(component.id, component.version);
        REQUIRE(lookup);
        CHECK(lookup.value() == component);
        for (const auto& field : component.properties) {
            CHECK(field.mutability == shark::PropertyMutability::scene_owner_write);
            CHECK_FALSE(field.display_name.empty());
            CHECK(property(component.id, field.id) == field);
        }
    }
    REQUIRE(catalog[0].properties.size() == 1);
    REQUIRE(catalog[1].properties.size() == 3);
    const auto& name = catalog[0].properties[0];
    const auto& translation = catalog[1].properties[0];
    const auto& rotation = catalog[1].properties[1];
    const auto& scale = catalog[1].properties[2];
    CHECK(name.id == PropertyId::name_value);
    CHECK(translation.id == PropertyId::transform_translation);
    CHECK(rotation.id == PropertyId::transform_rotation);
    CHECK(scale.id == PropertyId::transform_scale);
    CHECK(static_cast<std::uint32_t>(name.id) == 1);
    CHECK(static_cast<std::uint32_t>(translation.id) == 2);
    CHECK(static_cast<std::uint32_t>(rotation.id) == 3);
    CHECK(static_cast<std::uint32_t>(scale.id) == 4);
    CHECK(name.key == "value");
    CHECK(translation.key == "translation");
    CHECK(rotation.key == "rotation");
    CHECK(scale.key == "scale");
    CHECK(name.type == shark::PropertyType::utf8_text);
    CHECK(translation.type == shark::PropertyType::float64_vector3);
    CHECK(rotation.type == shark::PropertyType::float64_quaternion_xyzw);
    CHECK(scale.type == shark::PropertyType::float64_vector3);
    CHECK(name.unit == shark::PropertyUnit::none);
    CHECK(translation.unit == shark::PropertyUnit::meters);
    CHECK(rotation.unit == shark::PropertyUnit::dimensionless);
    CHECK(scale.unit == shark::PropertyUnit::dimensionless);
}

TEST_CASE("schema defaults reconstruct existing components with explicit xyzw quaternion order",
          "[schema]") {
    const auto name = property(ComponentSchemaId::name, PropertyId::name_value);
    const auto translation =
        property(ComponentSchemaId::transform, PropertyId::transform_translation);
    const auto rotation = property(ComponentSchemaId::transform, PropertyId::transform_rotation);
    const auto scale = property(ComponentSchemaId::transform, PropertyId::transform_scale);
    const auto& text = std::get<std::string>(name.default_value);
    const auto& position = std::get<Triple>(translation.default_value);
    const auto& xyzw = std::get<QuaternionArray>(rotation.default_value);
    const auto& dimensions = std::get<Triple>(scale.default_value);
    CHECK(text == "Entity");
    CHECK(position == Triple{0, 0, 0});
    CHECK(xyzw == QuaternionArray{0, 0, 0, 1});
    CHECK(dimensions == Triple{1, 1, 1});
    const shark::Name default_name{text};
    const shark::Transform default_transform{{position[0], position[1], position[2]},
                                             {xyzw[3], xyzw[0], xyzw[1], xyzw[2]},
                                             {dimensions[0], dimensions[1], dimensions[2]}};
    CHECK(default_name == shark::Name{});
    CHECK(default_transform == shark::Transform{});
    name_agrees(default_name);
    transform_agrees(default_transform);
    auto owner = scene();
    const auto entity = owner->create_entity(seed());
    REQUIRE(entity);
    const auto state = owner->entity_state(entity.value());
    REQUIRE(state);
    CHECK(state.value().name == default_name);
    CHECK(state.value().local_transform == default_transform);
}

TEST_CASE("schema metadata and defaults are owned copies isolated from later discovery",
          "[schema]") {
    const auto original = shark::component_schemas();
    auto changed = shark::component_schemas();
    changed[0].stable_id = "caller-edited";
    changed[0].version = 9;
    changed[0].required = false;
    changed[0].removable = true;
    changed[0].properties[0].key = "other";
    std::get<std::string>(changed[0].properties[0].default_value) = "Caller";
    std::get<shark::TextConstraints>(changed[0].properties[0].constraints).maximum_bytes = 1;
    std::get<Triple>(changed[1].properties[0].default_value)[0] = 99;
    changed[1].properties.clear();
    auto single = shark::component_schema(ComponentSchemaId::transform);
    REQUIRE(single);
    single.value().properties[1].default_value = QuaternionArray{1, 2, 3, 4};
    auto field = property(ComponentSchemaId::transform, PropertyId::transform_scale);
    std::get<shark::Vector3Constraints>(field.constraints).minimum_absolute_component = 99;
    CHECK(shark::component_schemas() == original);
    const auto reloaded = shark::component_schema(ComponentSchemaId::transform);
    REQUIRE(reloaded);
    CHECK(reloaded.value() == original[1]);
    CHECK(property(ComponentSchemaId::transform, PropertyId::transform_scale) ==
          original[1].properties[2]);
}

TEST_CASE("schema lookups and validation reject unknown identities versions and value types",
          "[schema]") {
    for (const auto unknown : std::array{0U, 9U, std::numeric_limits<std::uint32_t>::max()}) {
        const auto id = static_cast<ComponentSchemaId>(unknown);
        schema_failure(shark::component_schema(id), "schema.lookup");
        schema_failure(shark::property_schema(id, PropertyId::name_value), "schema.property");
        schema_failure(shark::validate_component(id, 1, shark::Name{}), "schema.validate");
    }
    for (const auto version : std::array{0U, 2U, std::numeric_limits<std::uint32_t>::max()}) {
        for (const auto id :
             std::array{ComponentSchemaId::name, ComponentSchemaId::transform,
                        ComponentSchemaId::camera, ComponentSchemaId::mesh_renderer,
                        ComponentSchemaId::rigid_body, ComponentSchemaId::script,
                        ComponentSchemaId::audio_source, ComponentSchemaId::audio_listener}) {
            const auto lookup = shark::component_schema(id, version);
            schema_failure(lookup, "schema.lookup");
            CHECK(lookup.error().message.find("supported version is 1") != std::string::npos);
            schema_failure(shark::property_schema(id, PropertyId::name_value, version),
                           "schema.property");
            schema_failure(shark::validate_component(id, version, shark::Name{}),
                           "schema.validate");
        }
    }
    for (const auto unknown : std::array{0U, 5U, std::numeric_limits<std::uint32_t>::max()}) {
        for (const auto id : std::array{ComponentSchemaId::name, ComponentSchemaId::transform}) {
            schema_failure(shark::property_schema(id, static_cast<PropertyId>(unknown)),
                           "schema.property");
        }
    }
    for (const auto field :
         std::array{PropertyId::transform_translation, PropertyId::transform_rotation,
                    PropertyId::transform_scale}) {
        schema_failure(shark::property_schema(ComponentSchemaId::name, field), "schema.property");
    }
    schema_failure(shark::property_schema(ComponentSchemaId::transform, PropertyId::name_value),
                   "schema.property");
    schema_failure(shark::validate_component(ComponentSchemaId::name, 1, shark::Transform{}),
                   "schema.validate");
    schema_failure(shark::validate_component(ComponentSchemaId::transform, 1, shark::Name{}),
                   "schema.validate");
}

TEST_CASE("Name schema constraints agree with UTF8 byte and control validation", "[schema]") {
    const auto field = property(ComponentSchemaId::name, PropertyId::name_value);
    const auto rules = std::get<shark::TextConstraints>(field.constraints);
    CHECK(rules.minimum_bytes == 1);
    CHECK(rules.maximum_bytes == 256);
    CHECK(rules.maximum_bytes == shark::maximum_name_bytes);
    CHECK(rules.require_utf8);
    CHECK(rules.forbid_c0_c1_del);
    CHECK_FALSE(rules.unique);
    CHECK_FALSE(rules.normalizes_unicode);
    const std::vector<shark::Name> names{
        {"a"},
        {std::string(rules.maximum_bytes, 'x')},
        {std::string(rules.maximum_bytes + 1, 'x')},
        {""},
        {" "},
        {"A\nB"},
        {std::string("A\0B", 3)},
        {std::string(1, '\x7f')},
        {"\xc2\x80"},
        {"\xc0\xaf"},
        {"\xed\xa0\x80"},
        {"\xe2\x82"},
        {"\xc3\xa9"},
        {"e\xcc\x81"},
        {"\xf0\x9f\x8c\x8a"},
    };
    for (const auto& name : names) {
        name_agrees(name);
    }
    std::string multibyte;
    for (std::size_t index = 0; index < rules.maximum_bytes / 2; ++index) {
        multibyte += "\xc3\xa9";
    }
    REQUIRE(multibyte.size() == rules.maximum_bytes);
    CHECK(shark::validate_component(ComponentSchemaId::name, 1, shark::Name{multibyte}));
    multibyte += "\xc3\xa9";
    CHECK_FALSE(shark::validate_component(ComponentSchemaId::name, 1, shark::Name{multibyte}));
}

TEST_CASE("Transform schema ranges allow signed scale at the absolute floor and finite doubles",
          "[schema]") {
    const auto translation =
        property(ComponentSchemaId::transform, PropertyId::transform_translation);
    const auto scale = property(ComponentSchemaId::transform, PropertyId::transform_scale);
    const auto position_rules = std::get<shark::Vector3Constraints>(translation.constraints);
    const auto scale_rules = std::get<shark::Vector3Constraints>(scale.constraints);
    for (const auto& rules : std::array{position_rules, scale_rules}) {
        CHECK(rules.minimum_component == std::numeric_limits<double>::lowest());
        CHECK(rules.maximum_component == std::numeric_limits<double>::max());
        CHECK(rules.finite_only);
    }
    CHECK_FALSE(position_rules.minimum_absolute_component);
    REQUIRE(scale_rules.minimum_absolute_component);
    CHECK(*scale_rules.minimum_absolute_component == 1e-6);
    CHECK(*scale_rules.minimum_absolute_component == shark::transform_minimum_scale);
    const auto floor = *scale_rules.minimum_absolute_component;
    for (const auto magnitude :
         std::array{floor, std::nextafter(floor, 1.0), 1.0, std::numeric_limits<double>::max()}) {
        for (const auto sign : std::array{-1.0, 1.0}) {
            shark::Transform value;
            value.scale = {sign * magnitude, magnitude, -magnitude};
            CHECK(shark::validate_component(ComponentSchemaId::transform, 1, value));
            transform_agrees(value);
        }
    }
    for (int axis = 0; axis < 3; ++axis) {
        for (const auto value :
             std::array{0.0, -0.0, std::nextafter(floor, 0.0), -std::nextafter(floor, 0.0)}) {
            shark::Transform candidate;
            candidate.scale[axis] = value;
            CHECK_FALSE(shark::validate_component(ComponentSchemaId::transform, 1, candidate));
            transform_agrees(candidate);
        }
    }
    shark::Transform extreme;
    extreme.translation = {position_rules.minimum_component, position_rules.maximum_component,
                           std::numeric_limits<double>::denorm_min()};
    CHECK(shark::validate_component(ComponentSchemaId::transform, 1, extreme));
    transform_agrees(extreme);
}

TEST_CASE("Transform schema delegates finite and quaternion canonicalization rules", "[schema]") {
    const auto rotation = property(ComponentSchemaId::transform, PropertyId::transform_rotation);
    const auto rules = std::get<shark::QuaternionConstraints>(rotation.constraints);
    CHECK(rules.minimum_component == std::numeric_limits<double>::lowest());
    CHECK(rules.maximum_component == std::numeric_limits<double>::max());
    CHECK(rules.finite_only);
    CHECK(rules.require_nonzero);
    CHECK(rules.normalizes_input);
    CHECK(rules.canonical_sign == shark::QuaternionSignPolicy::positive_w_then_xyz);
    for (const auto magnitude : std::array{std::numeric_limits<double>::denorm_min(), 2.0,
                                           std::numeric_limits<double>::max()}) {
        shark::Transform candidate;
        candidate.translation = {-0.0, 0.0, -0.0};
        candidate.rotation = {-magnitude, magnitude, -magnitude, magnitude};
        const auto result = shark::validate_component(ComponentSchemaId::transform, 1, candidate);
        REQUIRE(result);
        const auto& canonical = std::get<shark::Transform>(result.value());
        CHECK(canonical.rotation == shark::math::Quat{0.5, -0.5, 0.5, -0.5});
        CHECK_FALSE(std::signbit(canonical.translation.x));
        CHECK_FALSE(std::signbit(canonical.translation.z));
        transform_agrees(candidate);
    }
    for (int nonzero = 0; nonzero < 3; ++nonzero) {
        shark::Transform candidate;
        candidate.rotation = {0, 0, 0, 0};
        candidate.rotation[nonzero] = -2;
        const auto result = shark::validate_component(ComponentSchemaId::transform, 1, candidate);
        REQUIRE(result);
        const auto& canonical = std::get<shark::Transform>(result.value());
        CHECK(canonical.rotation[nonzero] == 1);
        CHECK(canonical.rotation.w == 0);
        CHECK_FALSE(std::signbit(canonical.rotation.w));
        transform_agrees(candidate);
    }
    shark::Transform zero;
    zero.rotation = {0, 0, 0, 0};
    CHECK_FALSE(shark::validate_component(ComponentSchemaId::transform, 1, zero));
    transform_agrees(zero);
    for (const auto invalid : std::array{std::numeric_limits<double>::infinity(),
                                         -std::numeric_limits<double>::infinity(),
                                         std::numeric_limits<double>::quiet_NaN()}) {
        for (int axis = 0; axis < 3; ++axis) {
            shark::Transform candidate;
            candidate.translation[axis] = invalid;
            CHECK_FALSE(shark::validate_component(ComponentSchemaId::transform, 1, candidate));
            transform_agrees(candidate);
            candidate = {};
            candidate.scale[axis] = invalid;
            CHECK_FALSE(shark::validate_component(ComponentSchemaId::transform, 1, candidate));
            transform_agrees(candidate);
        }
        for (int axis = 0; axis < 4; ++axis) {
            shark::Transform candidate;
            candidate.rotation[axis] = invalid;
            CHECK_FALSE(shark::validate_component(ComponentSchemaId::transform, 1, candidate));
            transform_agrees(candidate);
        }
    }
}

TEST_CASE("pure schema validation agrees with Scene setters and preserves owned results",
          "[schema]") {
    auto owner = scene();
    const auto entity = owner->create_entity(seed());
    REQUIRE(entity);
    for (const auto& name : std::vector<shark::Name>{
             {"Player"}, {"\xc3\xa9"}, {""}, {"line\n"}, {std::string(257, 'a')}}) {
        const auto before = owner->stats();
        REQUIRE(before);
        auto validated = shark::validate_component(ComponentSchemaId::name, 1, name);
        const auto after_validation = owner->stats();
        REQUIRE(after_validation);
        CHECK(after_validation.value().revision == before.value().revision);
        const auto written = owner->set_name(entity.value(), name);
        REQUIRE(written.has_value() == validated.has_value());
        if (validated) {
            const auto state = owner->entity_state(entity.value());
            REQUIRE(state);
            CHECK(state.value().name == std::get<shark::Name>(validated.value()));
            std::get<shark::Name>(validated.value()).value = "Only the result changes";
            const auto reloaded = owner->entity_state(entity.value());
            REQUIRE(reloaded);
            CHECK(reloaded.value().name == name);
        }
    }
    std::vector<shark::Transform> values(4);
    values[0].translation = {2, -3, 4};
    values[0].rotation = {-2, 0, 0, 0};
    values[0].scale = {-2, 3, 1};
    values[1].scale = {1e-6, -1e-6, 1};
    values[2].scale.x = 0;
    values[3].rotation = {0, 0, 0, 0};
    for (const auto& value : values) {
        const auto before = owner->stats();
        REQUIRE(before);
        const auto validated = shark::validate_component(ComponentSchemaId::transform, 1, value);
        const auto after_validation = owner->stats();
        REQUIRE(after_validation);
        CHECK(after_validation.value().revision == before.value().revision);
        const auto written = owner->set_transform(entity.value(), value);
        REQUIRE(written.has_value() == validated.has_value());
        if (validated) {
            const auto state = owner->entity_state(entity.value());
            REQUIRE(state);
            CHECK(state.value().local_transform == std::get<shark::Transform>(validated.value()));
        }
    }
}

TEST_CASE("local schema validity does not promise hierarchy world feasibility", "[schema]") {
    auto owner = scene();
    auto parent_seed = seed();
    parent_seed.transform.scale = {1e200, 1e200, 1e200};
    const auto parent = owner->create_entity(parent_seed);
    REQUIRE(parent);
    auto child_seed = seed();
    child_seed.identity = shark::AuthoredEntityId{fixed_id("00000000-0000-4000-8000-000000000003")};
    child_seed.parent = parent.value();
    const auto child = owner->create_entity(child_seed);
    REQUIRE(child);
    const auto before = owner->stats();
    REQUIRE(before);
    shark::Transform local;
    local.scale = {1e200, 1e200, 1e200};
    const auto valid = shark::validate_component(ComponentSchemaId::transform, 1, local);
    REQUIRE(valid);
    CHECK_FALSE(owner->set_transform(child.value(), std::get<shark::Transform>(valid.value())));
    const auto after = owner->stats();
    REQUIRE(after);
    CHECK(after.value().revision == before.value().revision);
    const auto state = owner->entity_state(child.value());
    REQUIRE(state);
    CHECK(state.value().local_transform == shark::Transform{});
}

TEST_CASE("script source validation and schema use bounded project-relative Lua paths",
          "[schema]") {
    const shark::Script initial{};
    CHECK(initial.source == "scripts/main.lua");
    CHECK(initial.enabled);
    CHECK(shark::validate_script(initial));
    CHECK(shark::validate_script({"scripts/npc/combat.lua", false}));
    const auto schema = shark::component_schema(ComponentSchemaId::script);
    REQUIRE(schema);
    CHECK_FALSE(schema.value().required);
    CHECK(schema.value().removable);
    CHECK(std::get<std::string>(schema.value().properties[0].default_value) == initial.source);
    CHECK(
        std::get<shark::TextConstraints>(schema.value().properties[0].constraints).minimum_bytes ==
        shark::script_minimum_source_path_bytes);
    CHECK(std::get<bool>(schema.value().properties[1].default_value));
    CHECK(shark::validate_component(ComponentSchemaId::script, 1, initial));
    CHECK_FALSE(shark::validate_component(ComponentSchemaId::script, 1, shark::Name{}));

    const std::array invalid{std::string{},
                             std::string{"main.lua"},
                             std::string{"Scripts/main.lua"},
                             std::string{"scripts/.lua"},
                             std::string{"scripts/main.LUA"},
                             std::string{"scripts/../outside.lua"},
                             std::string{"scripts//outside.lua"},
                             std::string{"scripts/CON.lua"},
                             std::string{"scripts/a\\b.lua"},
                             std::string{"scripts/a"} + char{0x7f} + ".lua",
                             std::string{"scripts/a"} + static_cast<char>(0xff) + ".lua"};
    for (const auto& source : invalid) {
        INFO(source);
        const shark::Script value{source, true};
        CHECK_FALSE(shark::validate_script(value));
        CHECK_FALSE(shark::validate_component(ComponentSchemaId::script, 1, value));
    }
    std::string maximum{"scripts/"};
    for (int i = 0; i < 15; ++i)
        maximum += std::string(255, 'a') + '/';
    maximum += std::string(244, 'b') + ".lua";
    REQUIRE(maximum.size() == shark::script_maximum_source_path_bytes);
    CHECK(shark::validate_script({maximum, true}));
    maximum.insert(8, "a");
    CHECK_FALSE(shark::validate_script({maximum, true}));
}

TEST_CASE("scene script writes are revisioned copied and preserve deferred boundaries",
          "[schema]") {
    auto owner = scene();
    auto invalid_seed = seed();
    invalid_seed.script = shark::Script{"outside.lua", true};
    CHECK_FALSE(owner->create_entity(invalid_seed));
    auto initial_seed = seed();
    initial_seed.script = shark::Script{"scripts/first.lua", false};
    auto entity = owner->create_entity(initial_seed);
    REQUIRE(entity);
    const auto original = owner->entity_state(entity.value());
    REQUIRE(original);
    CHECK(original.value().script == initial_seed.script);
    const auto before = owner->stats();
    REQUIRE(before);
    CHECK(owner->set_script(entity.value(), initial_seed.script));
    CHECK(owner->stats().value().revision == before.value().revision);
    CHECK_FALSE(owner->set_script(entity.value(), shark::Script{"scripts/../bad.lua", true}));
    CHECK(owner->stats().value().revision == before.value().revision);

    const auto inspected =
        owner->inspect_entity(entity.value(), {false, false, false, false, false, false, true});
    REQUIRE(inspected);
    REQUIRE(inspected.value().entities().size() == 1);
    CHECK(inspected.value().entities()[0].script == initial_seed.script);
    const auto base = shark::SceneRevision{before.value().instance, before.value().revision};
    auto candidate = shark::scene_detail::SceneEditAccess::prepare(*owner, base);
    REQUIRE(candidate);
    CHECK(candidate.value()->entity_state(entity.value()).value().script == initial_seed.script);
    CHECK(
        candidate.value()->set_script(entity.value(), shark::Script{"scripts/changed.lua", true}));
    CHECK(owner->entity_state(entity.value()).value().script == initial_seed.script);
    CHECK(shark::scene_detail::SceneEditAccess::commit(*owner, *candidate.value(), base));
    CHECK(owner->entity_state(entity.value()).value().script->source == "scripts/changed.lua");

    auto pending =
        owner->defer_set_script(entity.value(), shark::Script{"scripts/next.lua", false});
    REQUIRE(pending);
    CHECK_FALSE(owner->set_script(entity.value(), std::nullopt));
    const auto applied = owner->apply_deferred();
    REQUIRE(applied);
    REQUIRE(applied.value().outcomes.size() == 1);
    CHECK(applied.value().outcomes[0].kind == shark::SceneMutationKind::set_script);
    CHECK(applied.value().outcomes[0].result);
    CHECK(owner->entity_state(entity.value()).value().script->source == "scripts/next.lua");
    CHECK_FALSE(
        owner->defer_set_script(entity.value(), shark::Script{"scripts/../../bad.lua", true}));
    CHECK(owner->set_script(entity.value(), std::nullopt));
    CHECK_FALSE(owner->entity_state(entity.value()).value().script);
    CHECK(owner->destroy_entity(entity.value()));
    CHECK_FALSE(owner->set_script(entity.value(), shark::Script{}));
}

TEST_CASE("script deferred queue is bounded and replica metadata stays inert", "[schema]") {
    auto created = shark::Scene::create(
        shark::AuthoredSceneScope{shark::SceneId{fixed_id("00000000-0000-4000-8000-000000000001")}},
        {.max_entities = 2, .max_pending_mutations = 1, .max_hierarchy_depth = 2});
    REQUIRE(created);
    auto owner = std::move(created).value();
    auto entity = owner->create_entity(seed());
    REQUIRE(entity);
    REQUIRE(owner->defer_set_script(entity.value(), shark::Script{"scripts/first.lua", true}));
    CHECK_FALSE(owner->defer_set_script(entity.value(), shark::Script{"scripts/second.lua", true}));
    CHECK(owner->stats().value().pending_mutations == 1);
    REQUIRE(owner->apply_deferred());
    CHECK(owner->entity_state(entity.value()).value().script->source == "scripts/first.lua");

    const auto id = fixed_id("00000000-0000-4000-8000-000000000003");
    auto replica = shark::Scene::create(
        shark::ReplicaSceneScope{shark::WorldId{id}, shark::ReplicaSessionId{id}});
    REQUIRE(replica);
    shark::EntitySeed replica_seed{
        shark::WorldEntityId{id},
        shark::AuthorityStamp{shark::RegionId{id}, shark::RegionInstanceId{id}, 1}};
    replica_seed.script = shark::Script{"scripts/presentation.lua", false};
    const auto replica_entity = replica.value()->create_entity(replica_seed);
    REQUIRE(replica_entity);
    CHECK(replica.value()->entity_state(replica_entity.value()).value().script ==
          replica_seed.script);
}

TEST_CASE("Audio schemas require a clip and validate finite gain and ordered distances",
          "[schema]") {
    const auto source = ComponentSchemaId::audio_source;
    const auto listener = ComponentSchemaId::audio_listener;
    const auto clip = property(source, PropertyId::audio_source_clip);
    CHECK(clip.type == shark::PropertyType::asset_id);
    CHECK(std::holds_alternative<std::monostate>(clip.default_value));
    CHECK(std::get<shark::AssetIdConstraints>(clip.constraints) ==
          shark::AssetIdConstraints{true, true});
    const auto min = property(source, PropertyId::audio_source_min_distance);
    const auto max = property(source, PropertyId::audio_source_max_distance);
    CHECK(min.unit == shark::PropertyUnit::meters);
    CHECK(max.unit == shark::PropertyUnit::meters);
    CHECK(std::get<shark::ScalarConstraints>(max.constraints) ==
          shark::ScalarConstraints{0, 1000000, false, true, true});
    const shark::AudioSource initial{
        shark::AssetId{fixed_id("00000000-0000-4000-8000-000000000003")}};
    CHECK(std::get<double>(min.default_value) == initial.min_distance);
    CHECK(std::get<double>(max.default_value) == initial.max_distance);
    CHECK(std::get<bool>(property(listener, PropertyId::audio_listener_enabled).default_value));
    CHECK(shark::validate_component(listener, 1, shark::AudioListener{false}));
    CHECK_FALSE(shark::validate_component(listener, 1, initial));
    CHECK_FALSE(shark::validate_component(source, 1, shark::AudioListener{}));

    const auto inf = std::numeric_limits<double>::infinity();
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    const auto valid = [&](double volume, double near_distance, double far_distance) {
        auto value = initial;
        value.volume = volume;
        value.min_distance = near_distance;
        value.max_distance = far_distance;
        return shark::validate_component(source, 1, value).has_value();
    };
    CHECK(valid(0, 0, 1000000));
    CHECK(valid(1, 1, 2));
    CHECK_FALSE(valid(-.1, 0, 1));
    CHECK_FALSE(valid(1.1, 0, 1));
    CHECK_FALSE(valid(nan, 0, 1));
    CHECK_FALSE(valid(1, -1, 1));
    CHECK_FALSE(valid(1, 2, 2));
    CHECK_FALSE(valid(1, 3, 2));
    CHECK_FALSE(valid(1, nan, 1));
    CHECK_FALSE(valid(1, 0, inf));
    CHECK_FALSE(valid(1, 0, 1000001));
}

TEST_CASE("Audio values survive scene copies and delayed removal respects revision and capacity",
          "[schema]") {
    auto created = shark::Scene::create(
        shark::AuthoredSceneScope{shark::SceneId{fixed_id("00000000-0000-4000-8000-000000000001")}},
        {.max_pending_mutations = 2});
    REQUIRE(created);
    auto owner = std::move(created).value();
    auto initial = seed();
    initial.audio_source = shark::AudioSource{
        shark::AssetId{fixed_id("00000000-0000-4000-8000-000000000003")}, .75, true};
    initial.audio_listener = shark::AudioListener{false};
    auto invalid = initial;
    invalid.audio_source->max_distance = 0;
    CHECK_FALSE(owner->create_entity(invalid));
    CHECK_FALSE(owner->defer_create(invalid));
    const auto entity = owner->create_entity(initial);
    REQUIRE(entity);
    const auto handle = entity.value();
    const auto omitted = owner->inspect_entity(handle, {});
    REQUIRE(omitted);
    CHECK_FALSE(omitted.value().entities().front().audio_source);
    CHECK_FALSE(omitted.value().entities().front().audio_listener);
    const auto base = omitted.value().revision();
    CHECK(owner->set_audio_source(handle, initial.audio_source));
    CHECK(owner->set_audio_listener(handle, initial.audio_listener));
    CHECK_FALSE(owner->set_audio_source(handle, invalid.audio_source));
    CHECK_FALSE(owner->defer_set_audio_source(handle, invalid.audio_source));
    auto candidate = shark::scene_detail::SceneEditAccess::prepare(*owner, base);
    REQUIRE(candidate);
    const auto copied = candidate.value()->entity_state(handle);
    REQUIRE(copied);
    CHECK(copied.value().audio_source == initial.audio_source);
    CHECK(copied.value().audio_listener == initial.audio_listener);
    REQUIRE(candidate.value()->set_audio_listener(handle, shark::AudioListener{}));
    REQUIRE(shark::scene_detail::SceneEditAccess::commit(*owner, *candidate.value(), base));
    const auto page = owner->inspect_entity(handle, {.audio_source = true, .audio_listener = true});
    REQUIRE(page);
    REQUIRE(owner->defer_set_audio_source(handle, std::nullopt));
    REQUIRE(owner->defer_set_audio_listener(handle, std::nullopt));
    CHECK_FALSE(owner->defer_set_audio_listener(handle, initial.audio_listener));
    CHECK_FALSE(owner->set_audio_source(handle, std::nullopt));
    const auto applied = owner->apply_deferred();
    REQUIRE(applied);
    CHECK(applied.value().revision_after == base.revision + 3);
    const auto removed = owner->entity_state(handle);
    REQUIRE(removed);
    CHECK_FALSE(removed.value().audio_source);
    CHECK_FALSE(removed.value().audio_listener);
    REQUIRE(owner->destroy_entity(handle));
    CHECK_FALSE(owner->set_audio_listener(handle, initial.audio_listener));
    CHECK_FALSE(owner->defer_set_audio_source(handle, initial.audio_source));
    CHECK(page.value().entities().front().audio_source == initial.audio_source);
    CHECK(page.value().entities().front().audio_listener == shark::AudioListener{});
}
