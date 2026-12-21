// From the repository root with Lua 5.3 (LUA_SRC contains lua.hpp and liblua.a):
// c++ -std=c++14 -pthread -I. -I"$LUA_SRC" -include lua.hpp *.cpp tests/parallel_duels.cpp "$LUA_SRC/liblua.a" -o /tmp/parallel_duels
#ifdef NDEBUG
#error "Run this test with assertions enabled"
#endif
#include "ocgapi.h"
#include "ygoenv.h"
#include "card.h"
#include "duel.h"
#include "effect.h"
#include "field.h"
#include "interpreter.h"
#include <cstring>
#include <cstdlib>
#include <array>
#include <cassert>
#include <thread>
#include <vector>

static uint32_t normal_card(uint32_t code, card_data* data) {
	data->code = code;
	data->type = TYPE_NORMAL | TYPE_MONSTER;
	data->level = 4;
	return 0;
}

// Normal monsters need no card scripts. Leave the startup scripts empty.
static uint8_t* empty_script(const char*, int* len) {
	static uint8_t empty = 0;
	*len = 0;
	return &empty;
}

static std::vector<uint8_t> play(bool v2, bool training) {
	uint32_t seeds[SEED_COUNT] = {42, 123};
	ygoenv::duel_ptr game;
	intptr_t handle;
	if(training) {
		game = v2 ? ygoenv::make_duel_v2(seeds) : ygoenv::make_duel(seeds[0]);
		handle = ygoenv::handle(game);
	} else {
		handle = v2 ? create_duel_v2(seeds) : create_duel(seeds[0]);
	}
	auto& engine = *reinterpret_cast<duel*>(handle);
	assert(engine.rng_version == (v2 ? 2 : 1));
	mtrandom expected;
	if(v2)
		expected.seed(seeds, SEED_COUNT);
	else
		expected.seed(seeds[0]);
	for(int n = 0; n < 16; ++n)
		assert(engine.random.rand() == expected.rand());
	for(int player = 0; player < 2; ++player) {
		set_player_info(handle, player, 8000, 5, 1);
		for(int i = 0; i < 6; ++i)
			new_card(handle, 1000 + i, player, player, LOCATION_DECK, 0, POS_FACEDOWN_DEFENSE);
	}
	start_duel(handle, 5u << 16);
	std::vector<uint8_t> trace;
	for(int i = 0; i < 500; ++i) {
		auto status = process(handle);
		uint8_t buffer[SIZE_MESSAGE_BUFFER];
		auto size = get_message(handle, buffer);
		trace.insert(trace.end(), buffer, buffer + size);
		if(status & PROCESSOR_WAITING) {
			if(!size) continue;
			// Pass every turn until a player runs out of cards.
			assert(buffer[0] == MSG_SELECT_IDLECMD || buffer[0] == MSG_SELECT_CHAIN);
			set_responsei(handle, buffer[0] == MSG_SELECT_IDLECMD ? 7 : -1);
		}
		if(size == 3 && buffer[0] == MSG_WIN) {
			if(!training)
				end_duel(handle);
			assert(buffer[2] == 2);
			return trace;
		}
	}
	std::abort();
}

static void check_effect_order() {
	duel game;
	auto owner = game.new_card(1000);
	auto a = game.new_effect();
	auto b = game.new_effect();
	for(auto e : {b, a}) {
		e->owner = owner;
		e->type = EFFECT_TYPE_SINGLE;
		e->code = EFFECT_UPDATE_ATTACK;
		owner->add_effect(e);
	}
	assert(a->id > b->id);
	const effect_set expected{b, a};
	assert(owner->effects_by_id() == expected);
	assert(effects_by_id({a, b}) == expected);
}

static uint32_t effect_card(uint32_t code, card_data* data) {
	data->code = code;
	data->type = TYPE_EFFECT | TYPE_MONSTER;
	data->level = 4;
	return 0;
}

static uint8_t* runaway_script(const char* name, int* len) {
	static const char kLoop[] =
		"function c999999.initial_effect(c)\n"
		"  pcall(function() while true do end end)\n"
		"  while true do end\n"
		"end\n";
	if (std::strstr(name, "c999999.lua")) {
		*len = static_cast<int>(sizeof(kLoop) - 1);
		return reinterpret_cast<uint8_t*>(const_cast<char*>(kLoop));
	}
	return empty_script(name, len);
}

static int g_lua_error_hits = 0;
static uint32_t count_lua_error(intptr_t pduel, uint32_t msg_type) {
	char buf[256] = {};
	get_log_message(pduel, buf);
	if (msg_type == 1 && std::strstr(buf, "Lua instruction limit exceeded"))
		++g_lua_error_hits;
	return 0;
}

static void check_lua_instruction_limit() {
	g_lua_error_hits = 0;
	set_card_reader(effect_card);
	set_script_reader(runaway_script);
	set_message_handler(count_lua_error);
	auto game = ygoenv::make_duel(7);
	ygoenv::set_lua_instruction_limit(game, 50000);
	new_card(ygoenv::handle(game), 999999, 0, 0, LOCATION_DECK, 0, POS_FACEDOWN_DEFENSE);
	assert(game->lua->instruction_limit_exceeded);
	assert(g_lua_error_hits > 0);
	set_message_handler(nullptr);
	set_card_reader(normal_card);
	set_script_reader(empty_script);
}

int main() {
	set_card_reader(normal_card);
	set_script_reader(empty_script);
	check_effect_order();
	check_lua_instruction_limit();
	const std::vector<uint8_t> reference[] = {play(false, false), play(true, false)};
	int length = 0;
	auto main_buffer = default_script_reader("ocgapi.h", &length);
	assert(main_buffer && length > 0);
	std::array<std::thread, 8> workers;
	for(auto& worker : workers)
		worker = std::thread([&] {
			int size = 0;
			auto buffer = default_script_reader("ocgapi.h", &size);
			assert(buffer && buffer != main_buffer && size == length);
			for(int i = 0; i < 100; ++i) {
				set_card_reader(normal_card);
				set_script_reader(empty_script);
				auto trace = play(i % 2, (i / 2) % 2);
				assert(trace == reference[i % 2]);
			}
		});
	for(auto& worker : workers)
		worker.join();
}
