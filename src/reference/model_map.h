#pragma once
// The original's models as the native game holds them.
#include "reference/state_map.h"

namespace airxonix::reference {
struct ModelPlace {
    std::string name;                                   // "models.balls[2]"
    uint32_t object, mesh;                              // addresses of the pointers; object 0: `mesh` is the drawn list itself
    engine::Model* (*model)(game::Models&, size_t);     // nullptr for a plain mesh
    engine::Mesh* (*plain)(game::Models&, size_t);
    size_t index;
};
std::span<const ModelPlace> model_places();
engine::Mesh& mesh_of(const ModelPlace&, game::Models&);

bool is_built(uint32_t reference_address);             // a mesh that is itself a variable of the program
void load_models(game::Models&);                        // everything that is built by now
void load_model(engine::Model&, uint32_t object);       // one ModelObject of the original
void load_mesh(engine::Mesh&, uint32_t list);           // one drawn list: count, corners, polygons. Mesh::id stays
// The lit corners of every model. `whole`: also what never changes after it was built: corners, normals, polygons.
void compare_models(const game::Models&, Differences&, bool whole, size_t limit = 40);
void compare_model(const std::string& name, const engine::Model&, uint32_t object, Differences&, bool whole, size_t limit = 40);
void compare_mesh(const std::string& name, const engine::Mesh&, uint32_t list, Differences&, bool whole, size_t limit = 40);

// Names of meshes on both sides, to see that the same one is drawn. Empty = not one of the game's models.
std::string mesh_name(const game::Models&, uint32_t id);
std::string original_mesh_name(uint32_t list);
// The native model behind a pointer to a ModelObject; nullptr when it is not one of the game's.
engine::Model* model_of(game::Models&, uint32_t object);

// How a model's normals were turned last is not in the original's memory: the harness watches the calls.
void watch_transform(uint32_t object, uint32_t matrix);
void watch_light(uint32_t object);
} // namespace airxonix::reference
