/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#ifndef STARK_REPLAYOPTIONS_H
#define STARK_REPLAYOPTIONS_H

#include "common/config-manager.h"
#include "common/translation.h"
#include "engines/stark/replay.h"

namespace Stark {

struct ReplaySetting {
	const char *key, *label;
	int initial, count;
	const char *choices[4];
};

static const ReplaySetting kSettings[] = {
	{"labels", _s("Object names"), 0, 2, {_s("Off"), _s("On")}},
	{"colors", _s("Marker colors"), 0, 3, {_s("Gold"), _s("By action"), _s("Ice blue")}},
	{"size", _s("Marker size"), 1, 3, {_s("Small"), _s("Normal"), _s("Large")}},
	{"hints", _s("Show item hints"), 0, 2, {_s("Off"), _s("On")}},
	{"speed", _s("Movement speed"), 0, 3, {_s("Normal"), _s("125%"), _s("150%")}},
	{"wheel", _s("Cycle inventory with mouse wheel"), 1, 2, {_s("Off"), _s("On")}},
	{"focus", _s("Pause on focus loss"), 1, 2, {_s("Off"), _s("On")}},
	{"checkpoints", _s("Rolling checkpoints"), 2, 4, {_s("Off"), _s("2 min"), _s("5 min"), _s("10 min")}},
	{"contrast", _s("White subtitles on black"), 0, 2, {_s("Off"), _s("On")}},
	{"run_mode", _s("Movement mode"), 0, 3, {_s("Original"), _s("Shift to run"), _s("Always run")}},
	{"accelerate", _s("Acceleration"), 1, 3, {_s("Off"), _s("2x"), _s("3x")}},
	{"opacity", _s("Marker opacity"), 0, 3, {_s("100%"), _s("80%"), _s("60%")}},
	{"captions", _s("Subtitle size"), 0, 3, {_s("Original"), _s("Compact"), _s("Large")}},
	{"seen", _s("Mark examined objects"), 0, 2, {_s("Off"), _s("On")}}};
static_assert(ARRAYSIZE(kSettings) == Replay::kCount, "Setting count");

static inline Common::String settingKey(int index) {
	return Common::String("tlj_") + kSettings[index].key;
}

static inline int settingValue(int index, const Common::String &domain) {
	const Common::String key = settingKey(index);
	const ReplaySetting &opt = kSettings[index];
	return ConfMan.hasKey(key, domain) ? CLIP(ConfMan.getInt(key, domain), 0, opt.count - 1) : opt.initial;
}

} // End of namespace Stark

#endif // STARK_REPLAYOPTIONS_H
