// Native PBR city-scale human role prefabs for g3d scenes.
// Local origin is between the feet; +y up, +z front. Dimensions are metres.
#pragma once

#include "rig.hpp"
#include "scene3d.hpp"
#include <array>

namespace rmtn::human3d {

enum class Role {
    Resident, Commuter, EvDriver, ChargingTechnician, GridEngineer, ConstructionWorker,
    OfficeWorker, HealthcareWorker, Student, Teacher, RetailWorker, TransitOperator,
};

constexpr std::array<Role, 12> all() {
    return { Role::Resident, Role::Commuter, Role::EvDriver,
             Role::ChargingTechnician, Role::GridEngineer, Role::ConstructionWorker,
             Role::OfficeWorker, Role::HealthcareWorker, Role::Student,
             Role::Teacher, Role::RetailWorker, Role::TransitOperator };
}

// A person who speaks: the head carries a painted face (eyes, brows, mouth) driven by a
// FaceTrack (expressions, gaze, blinks, mouth shapes; see rig::FaceTrack::say(words)). The
// face is drawn into a 512 px texture every frame; a human built without a Voice keeps the
// two dot eyes and costs nothing extra.
struct Voice {
    std::shared_ptr<const rig::FaceTrack> track;     // what the face does over time (null: a silent, blinking face)
    rig::FacePtr face;                               // null: rig::simpleFace()
    int fps = 30;                                    // frames per second of the scene the person is in
    Rectangle box{ 0.18f, 0.26f, 0.64f, 0.58f };        // the features' box on the head's front, 0..1
};

const char* name(Role role);
g3d::Object3D* add(g3d::Object3D& parent, Role role);
g3d::Object3D* add(g3d::Scene& scene, Role role);
g3d::Object3D* add(g3d::Object3D& parent, Role role, const Voice& voice);
g3d::Object3D* add(g3d::Scene& scene, Role role, const Voice& voice);

} // namespace rmtn::human3d
