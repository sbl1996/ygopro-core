#ifndef YGOENV_H_
#define YGOENV_H_

#include "ocgapi.h"
#include <memory>

class duel;

namespace ygoenv {

// Keep destruction in the core even when it is a shared library.
struct duel_deleter {
	OCGCORE_API void operator()(duel* game) const;
};
using duel_ptr = std::unique_ptr<duel, duel_deleter>;

// One owner per environment. These duels never enter the global registry.
// Pass handle(game) to the usual play APIs, but never call end_duel on it.
// As with create_duel, pass the engine seed after any replay-specific seeding.
OCGCORE_API duel_ptr make_duel(uint_fast32_t seed);
OCGCORE_API duel_ptr make_duel_v2(const uint32_t seeds[SEED_COUNT]);
OCGCORE_API void set_lua_instruction_limit(const duel_ptr& game, uint64_t limit);

inline intptr_t handle(const duel_ptr& game) {
	return reinterpret_cast<intptr_t>(game.get());
}
intptr_t handle(duel_ptr&&) = delete;

} // namespace ygoenv

#endif
