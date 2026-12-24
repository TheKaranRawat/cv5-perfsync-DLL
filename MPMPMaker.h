#pragma once
struct lua_State;

namespace MPMP
{
	// Call while the Lua "Game" table is on top of the stack.
	void RegisterLua(lua_State* L);
}
