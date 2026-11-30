#pragma once

#include "core/JSModuleObject.h"

JSValue nativeFilmPassModule();
JSValue nativeFilmPassBinding(const std::string& name);
JSValue nativeFilmPassConstructor();

inline constexpr JSModuleObject FilmPassModule{nativeFilmPassModule};
