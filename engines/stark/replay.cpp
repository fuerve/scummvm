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

#include "engines/stark/replay.h"

#include "backends/keymapper/keymap.h"
#include "backends/keymapper/keymapper.h"
#include "common/savefile.h"
#include "common/system.h"
#include "graphics/framelimiter.h"

#include "engines/stark/replayoptions.h"
#include "engines/stark/resources/item.h"
#include "engines/stark/savemetadata.h"
#include "engines/stark/services/diary.h"
#include "engines/stark/services/gameinterface.h"
#include "engines/stark/services/global.h"
#include "engines/stark/services/resourceprovider.h"
#include "engines/stark/services/services.h"
#include "engines/stark/services/stateprovider.h"
#include "engines/stark/services/userinterface.h"
#include "engines/stark/stark.h"

namespace Stark {

Replay &replay() {
	return StarkServices::instance().replayState;
}

static const char kOptionKeys[] = "1234567890qwer";

static const char kHistoryKeys[] = "qw1234567890";
static_assert(ARRAYSIZE(kOptionKeys) == Replay::kCount + 1, "One key per option");
static_assert(ARRAYSIZE(kHistoryKeys) == Replay::kSlotCount + 1, "One key per save slot");

void Replay::setup() {
	*this = Replay();
	reloadSettings();
}

void Replay::reloadSettings() {
	const int oldInterval = value[kInterval];
	for (int i = 0; i < kCount; ++i)
		value[i] = settingValue(i, ConfMan.getActiveDomainName());
	if (oldInterval != value[kInterval])
		elapsed = 0;
	if (panel == kOptions)
		refresh();
}

void Replay::option(int i, int direction) {
	value[i] = (value[i] + kSettings[i].count + direction) % kSettings[i].count;
	if (i == kInterval)
		elapsed = 0;
	ConfMan.setInt(settingKey(i), value[i]);
	refresh();
}

void Replay::search() {
	matches.clear();
	page = 0;
	Common::String needle = query;
	needle.toLowercase();
	for (int i = (int)StarkDiary->countDialog() - 1; i >= 0; --i) {
		const auto &dialog = StarkDiary->getDialog(i);
		for (int j = (int)dialog.lines.size() - 1; j >= 0; --j) {
			const auto &line = dialog.lines[j];
			Common::String speaker = "Speaker";
			if (line.characterId == StarkGlobal->getApril()->getCharacterIndex())
				speaker = "April";
			else if (line.characterId == dialog.characterId)
				speaker = dialog.characterName;
			Common::String result = speaker + ": " + line.line;
			Common::String lower = result;
			lower.toLowercase();
			if (needle.empty() || lower.contains(needle))
				matches.push_back(result);
		}
	}
	refresh();
}

void Replay::refresh() {
	for (auto &s : rows)
		s.clear();
	if (panel == kOptions) {
		rows[0] = "JOURNEY SETTINGS     /     Left click: next     Right click: previous";
		for (int i = 0; i < kCount; ++i)
			rows[i + 1] = Common::String::format("  %c     %s|%s", toupper(kOptionKeys[i]), kSettings[i].label, kSettings[i].choices[value[i]]);
	} else if (panel == kSearch) {
		rows[0] = "DIALOGUE     /     Type to search     Backspace to edit     Esc to close";
		rows[1] = "> " + query + "_";
		rows[3] = Common::String::format("Match %d of %u     /     Left and right to browse", matches.empty() ? 0 : page + 1, matches.size());
		if (!matches.empty())
			rows[5] = matches[page];
		else
			rows[5] = "No matching lines in the conversation log.";
	} else if (panel == kHistory) {
		rows[0] = "LOAD HISTORY     /     Select a key twice to load     Esc cancels";
		for (int i = 0; i < kSlotCount; ++i) {
			const int slot = Replay::kFirstSlot + i;
			Common::String file = StarkEngine::formatSaveName(ConfMan.getActiveDomainName().c_str(), slot);
			auto *save = g_system->getSavefileManager()->openForLoading(file);
			Common::String info = "Empty";
			if (save) {
				StateReadStream in(save);
				SaveMetadata md;
				if (md.read(&in, file) == Common::kNoError)
					info = Common::String::format("%04d-%02d-%02d    %02d:%02d:%02d     /     %u min played",
												  md.saveYear, md.saveMonth, md.saveDay, md.saveHour, md.saveMinute, md.saveSecond, md.totalPlayTime / 60000);
				else
					info = "Unreadable";
			}
			rows[i + 1] = Common::String::format("%s %c    %s     %s", pending == slot ? ">" : " ", toupper(kHistoryKeys[i]), i < kQuickSlots ? "Quick" : "Auto", info.c_str());
		}
		rows[kPanelRows - 1] = pending >= 0 ? "Press the same key again to replace current progress." : "Separate from your original numbered saves.";
	}
}

void StarkEngine::closePanel() {
	Replay &r = replay();
	if (r.panel == Replay::kClosed)
		return;
	if (r.panel == Replay::kOptions)
		ConfMan.flushToDisk();
	r.panel = Replay::kClosed;
	r.matches.clear();
	r.pending = -1;
	auto *map = _system->getEventManager()->getKeymapper()->getKeymap("game-shortcuts");
	if (map)
		map->setEnabled(_shortcutsWereEnabled);
	if (_panelPause.isActive())
		_panelPause.clear();
}

void StarkEngine::openPanel(Replay::Panel mode) {
	Replay &r = replay();
	r.clearHeld();
	r.pending = -1;
	r.noticeTime = 0;
	r.hover = -1;
	r.panel = mode;
	_panelPause = pauseEngine();
	auto *map = _system->getEventManager()->getKeymapper()->getKeymap("game-shortcuts");
	if (map) {
		_shortcutsWereEnabled = map->isEnabled();
		map->setEnabled(false);
	}
	if (r.panel == Replay::kSearch) {
		r.query.clear();
		r.search();
	} else
		r.refresh();
}

void StarkEngine::panelKey(const Common::KeyState &key) {
	Replay &r = replay();
	if (key.keycode == Common::KEYCODE_ESCAPE ||
		(r.panel == Replay::kOptions && key.keycode == Common::KEYCODE_h) ||
		(r.panel == Replay::kHistory && key.keycode == Common::KEYCODE_j)) {
		closePanel();
		return;
	}

	if (r.panel == Replay::kSearch) {
		if (key.keycode == Common::KEYCODE_LEFT || key.keycode == Common::KEYCODE_RIGHT) {
			if (!r.matches.empty()) {
				int n = (int)r.matches.size();
				r.page = (r.page + n + (key.keycode == Common::KEYCODE_RIGHT ? 1 : -1)) % n;
				r.refresh();
			}
		} else if (key.keycode == Common::KEYCODE_BACKSPACE && !r.query.empty()) {
			r.query.deleteLastChar();
			r.search();
		} else if (key.ascii >= 32 && key.ascii <= 126 && r.query.size() < 40) {
			r.query += (char)key.ascii;
			r.search();
		}
		return;
	}
	if (key.ascii < 32 || key.ascii > 126)
		return;
	const char *keys = r.panel == Replay::kOptions ? kOptionKeys : kHistoryKeys;
	const char *found = strchr(keys, tolower(key.ascii));
	if (!found)
		return;
	const int i = found - keys;
	if (r.panel == Replay::kOptions)
		r.option(i);
	else if (r.pending != Replay::kFirstSlot + i) {
		r.pending = Replay::kFirstSlot + i;
		r.refresh();
	} else {
		closePanel();
		restoreReplay(Replay::kFirstSlot + i);
	}
}

void StarkEngine::restoreReplay(int slot) {
	Replay &r = replay();
	r.pending = -1;
	r.clearHeld();
	r.noticeTime = 0;
	if (!canLoadGameStateCurrently() || loadGameState(slot).getCode() != Common::kNoError)
		r.message("No readable save in that slot");
	else
		r.elapsed = 0;
}

static const char *replayIndexKey(bool quick) {
	return quick ? "tlj_last_quick" : "tlj_last_auto";
}

static int slotCount(bool quick) {
	return quick ? Replay::kQuickSlots : Replay::kCheckpointSlots;
}

int Replay::lastSaveIndex(bool quick) {
	const char *key = replayIndexKey(quick);
	return ConfMan.hasKey(key) ? CLIP(ConfMan.getInt(key), -1, slotCount(quick) - 1) : -1;
}

void StarkEngine::saveReplay(bool quick) {
	Replay &r = replay();
	if (!canSaveGameStateCurrently() || StarkResourceProvider->hasLocationChangeRequest())
		return;
	const int index = (Replay::lastSaveIndex(quick) + 1) % slotCount(quick);
	const int slot = Replay::kFirstSlot + (quick ? 0 : Replay::kQuickSlots) + index;
	r.noticeTime = 0;
	r.pending = -1;
	StarkUserInterface->showHotspots(false);
	if (saveGameState(slot, quick ? "Quick save" : "Checkpoint", !quick).getCode() != Common::kNoError) {
		r.message("Save failed");
		return;
	}
	ConfMan.setInt(replayIndexKey(quick), index);
	ConfMan.flushToDisk();
	r.message(quick ? "Quick save complete" : "Checkpoint saved");
}

void StarkEngine::updateReplay() {
	Replay &r = replay();
	uint32 delta = MIN<uint32>(250, _frameLimiter->getLastFrameDuration());
	r.exploring = StarkUserInterface->canExplore() && !StarkResourceProvider->hasLocationChangeRequest();
	if (!r.exploring) {
		r.clean = false;
		r.clearHeld();
		r.pending = -1;
		r.noticeTime = 0;
		if (r.panel != Replay::kClosed)
			closePanel();
	}
	if (isPaused() || !r.exploring)
		return;
	if (r.noticeTime <= delta) {
		r.noticeTime = 0;
		r.pending = -1;
	} else
		r.noticeTime -= delta;
	static const uint32 minutes[] = {0, 2, 5, 10};
	uint32 limit = minutes[r.value[Replay::kInterval]] * 60000;
	if (limit && !r.clean) {
		r.elapsed += delta;
		if (r.elapsed < limit || StarkGameInterface->isAprilWalking())
			return;
		r.elapsed = 0;
		saveReplay(false);
	}
}

} // End of namespace Stark
