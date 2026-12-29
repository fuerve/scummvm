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

#include "common/algorithm.h"
#include "engines/stark/resources/sound.h"
#include "engines/stark/ui/world/gamewindow.h"
#include "engines/stark/scene.h"
#include "engines/stark/gfx/bitmap.h"
#include "engines/stark/gfx/color.h"
#include "graphics/surface.h"
#include "engines/stark/gfx/surfacerenderer.h"
#include "engines/stark/resources/pattable.h"
#include "engines/stark/gfx/driver.h"
#include "engines/stark/resources/anim.h"
#include "engines/stark/resources/knowledgeset.h"
#include "engines/stark/resources/image.h"
#include "engines/stark/resources/item.h"
#include "engines/stark/resources/location.h"
#include "engines/stark/resources/layer.h"
#include "engines/stark/services/global.h"
#include "engines/stark/services/services.h"
#include "engines/stark/services/staticprovider.h"
#include "engines/stark/services/gameinterface.h"
#include "engines/stark/services/userinterface.h"
#include "engines/stark/ui/cursor.h"
#include "engines/stark/ui/world/actionmenu.h"
#include "engines/stark/ui/world/inventorywindow.h"
#include "engines/stark/visual/text.h"
#include "engines/stark/visual/image.h"

namespace Stark {

enum MarkerColor {
	kGold,
	kCyan,
	kGreen,
	kViolet,
	kCoral
};

GameWindow::GameWindow(Gfx::Driver *gfx, Cursor *cursor, ActionMenu *actionMenu, InventoryWindow *inventory) :
		Window(gfx, cursor),
	_actionMenu(actionMenu),
	_inventory(inventory),
	_objectUnderCursor(nullptr),
	_displayExit(false) {
	_position = Common::Rect(Gfx::Driver::kGameViewportWidth, Gfx::Driver::kGameViewportHeight);
	_position.translate(0, Gfx::Driver::kTopBorderHeight);
	_visible = true;

	_markerRenderer = _gfx->createSurfaceRenderer();
	for (uint i = 0; i < ARRAYSIZE(_rows); ++i) {
		_rows[i] = new VisualText(_gfx);
		_rows[i]->setTargetWidth(560);
		_rows[i]->setFont(FontProvider::kSmallFont);
	}
	_rows[Replay::kPanelRows]->setColor(Gfx::Color(255, 230, 173));
	_rows[Replay::kPanelRows]->setBackgroundColor(Gfx::Color(16, 22, 33, 235));

	// Gold, cyan, green, violet and coral. Keep the high-contrast rim.
	const Gfx::Color palette[] = {
		{255, 190, 55}, {62, 203, 255}, {116, 232, 142}, {200, 146, 255}, {255, 111, 89}};
	Graphics::Surface icon;
	icon.create(56, 56, Gfx::Driver::getRGBAPixelFormat());
	for (int a = 0; a < 3; ++a) {
		const int alpha = 255 - a * 51;
		const uint32 rim = icon.format.ARGBToColor(alpha, 45, 24, 9);
		for (uint c = 0; c < ARRAYSIZE(palette); ++c) {
			const auto &rgb = palette[c];
			const uint32 light = icon.format.ARGBToColor(alpha, (rgb.r + 255) / 2, (rgb.g + 255) / 2, (rgb.b + 255) / 2);
			const uint32 color = icon.format.ARGBToColor(alpha, rgb.r, rgb.g, rgb.b);
			for (int y = 0; y < icon.h; ++y) {
				for (int x = 0; x < icon.w; ++x) {
					const int d = ABS(2 * x - 55) + ABS(2 * y - 55);
					uint32 pixel = 0;
					if (d <= 8)
						pixel = light;
					else if (d <= 14 || (d >= 26 && d <= 54))
						pixel = (d >= 32 && d <= 46) ? (y < 28 ? light : color) : rim;
					icon.setPixel(x, y, pixel);
				}
			}
			_markerBitmap[a][c] = _gfx->createBitmap(&icon);
			_markerBitmap[a][c]->setSamplingFilter(Gfx::Bitmap::kLinear);
		}
	}
	icon.free();
	_fadeRenderer = _gfx->createFadeRenderer();

	_exitArrow = StarkStaticProvider->getUIElement(StaticProvider::kExitArrow);
	_exitArrowLeft = StarkStaticProvider->getUIElement(StaticProvider::kExitArrowLeft);
	_exitArrowRight = StarkStaticProvider->getUIElement(StaticProvider::kExitArrowRight);

	_exitLeftBoundary = 5;
	_exitRightBoundary = Gfx::Driver::kGameViewportWidth - _exitArrowRight->getWidth() - 5;
}

GameWindow::~GameWindow() {
	for (auto &row : _markerBitmap)
		for (auto *bitmap : row)
			delete bitmap;
	for (auto *text : _rows)
		delete text;
	for (auto *label : _labels)
		delete label;
	delete _markerRenderer;
	delete _fadeRenderer;
}

// Use the same front-to-back order as checkObjectAtPos without touching cursor state.
bool GameWindow::markerHit(Gfx::RenderEntry *entry, int index, const Common::Point &p) const {
	const Common::Rect viewport = _gfx->gameViewport();
	const Common::Point mouse(viewport.left + (2 * p.x + 1) * viewport.width() / (2 * Gfx::Driver::kGameViewportWidth),
							  viewport.top + (2 * p.y + 1) * viewport.height() / (2 * Gfx::Driver::kGameViewportHeight));
	const Math::Ray ray = StarkScene->makeRayFromMouse(mouse);
	for (int i = (int)_renderEntries.size() - 1; i >= 0; --i) {
		Gfx::RenderEntry *candidate = _renderEntries[i];
		Common::Point relative;
		if (candidate->containsPoint(p, relative, Common::Rect()) || candidate->intersectRay(ray))
			return candidate == entry && entry->getOwner()->getHotspotIndexForPoint(relative) == index;
		if (candidate == entry)
			return false;
	}
	return false;
}

bool GameWindow::findMarkerPosition(Gfx::RenderEntry *entry, uint index, const Common::Rect &region, Common::Point &position) const {
	// Try the centre first, then finer grids for concave or partially obscured targets.
	for (int n = 1; n <= 8; n *= 2) {
		for (int y = 0; y < n; ++y) {
			for (int x = 0; x < n; ++x) {
				position = Common::Point(region.left + (2 * x + 1) * region.width() / (2 * n),
										 region.top + (2 * y + 1) * region.height() / (2 * n));
				if (markerHit(entry, index, position))
					return true;
			}
		}
	}
	return false;
}

static MarkerColor markerColor(Resources::PATTable *table, int selected) {
	const Replay &state = replay();
	if (state.value[Replay::kInventoryHints] && selected >= 0 &&
		table->getDefaultAction() == -1 && table->canPerformAction(selected))
		return kCoral;

	const int palette = state.value[Replay::kColors];
	if (palette == 2)
		return kCyan;
	if (palette != 1)
		return kGold;
	if (table->getDefaultAction() == Resources::PATTable::kActionExit)
		return kViolet;
	if (table->canPerformAction(Resources::PATTable::kActionTalk))
		return kGreen;
	return table->canPerformAction(Resources::PATTable::kActionUse) ? kGold : kCyan;
}

void GameWindow::collectMarkers() {
	_markers.clear();
	const Common::Rect view(Gfx::Driver::kGameViewportWidth, Gfx::Driver::kGameViewportHeight);
	for (Gfx::RenderEntry *entry : _renderEntries) {
		const Common::Rect bounds = entry->hotspotBounds();
		if (bounds.isEmpty() || !bounds.intersects(view))
			continue;
		Resources::ItemVisual *item = entry->getOwner();
		const Resources::Anim *anim = item->getAnim();
		if (!anim)
			continue;
		const Resources::Image *image = anim->hotspotImage();
		const uint count = image ? image->hotspotPolygons().size() : 1;
		for (uint i = 0; i < count; ++i) {
			Resources::PATTable *table = item->findChildWithOrder<Resources::PATTable>(i);
			if (!table || table->listPossibleActions().empty())
				continue;
			Common::Rect region = bounds;
			if (image) {
				const Resources::Image::Polygon &poly = image->hotspotPolygons()[i];
				if (poly.size() < 3)
					continue;
				region = Common::Rect(poly[0].x, poly[0].y, poly[0].x, poly[0].y);
				for (const Common::Point &v : poly)
					region.extend(v);
				region.translate(bounds.left, bounds.top);
				region.clip(bounds);
			}
			region.clip(view);
			if (region.isEmpty())
				continue;

			Common::Point position;
			if (!findMarkerPosition(entry, i, region, position))
				continue;

			Common::String name = item->getHotspotTitle(i);
			if (replay().value[Replay::kSeen]) {
				const auto &seen = replay().seen;
				if (Common::find(seen.begin(), seen.end(), item->getHotspotId(i)) != seen.end())
					name += " (seen)";
			}

			Marker marker = {position, name, markerColor(table, _inventory->getSelectedInventoryItem())};
			_markers.push_back(marker);
		}
	}
}

void GameWindow::drawPanel() {
	const Replay &r = replay();
	if (r.panel != Replay::kClosed) {
		const Gfx::Color ink(16, 24, 33, 247), line(220, 175, 86);
		_markerRenderer->fill(ink, Common::Point(20, 10), 600, 345);
		_markerRenderer->fill(line, Common::Point(20, 10), 600, 2);
		_markerRenderer->fill(line, Common::Point(38, 40), 564, 1);
		for (uint i = 0; i < ARRAYSIZE(r.rows); ++i) {
			if (r.rows[i].empty())
				continue;
			auto *text = _rows[i];
			if (r.panel == Replay::kOptions && i > 0) {
				const int split = r.rows[i].find('|');
				text->setText(r.rows[i].substr(0, split));
				text->setColor(Gfx::Color(242, 240, 233));
				auto *value = _rows[Replay::kPanelRows + i];
				value->setText(r.rows[i].substr(split + 1));
				value->setColor(Gfx::Color(255, 218, 135));
				const int y = 21 + 22 * i;
				if (r.hover == (int)i - 1) {
					_markerRenderer->fill(Gfx::Color(42, 82, 92, 255), Common::Point(36, y - 2), 566, 21);
					_markerRenderer->fill(line, Common::Point(36, y - 2), 3, 21);
				} else if (i % 2)
					_markerRenderer->fill(Gfx::Color(30, 43, 54, 240), Common::Point(36, y - 2), 566, 20);
				text->render(Common::Point(42, y));
				value->render(Common::Point(432, y));
				continue;
			}
			text->setText(r.rows[i]);
			text->setColor(i == 0 || i == 14 || r.rows[i].hasPrefix(">") ? Gfx::Color(255, 215, 131) : Gfx::Color(246, 245, 237));
			text->render(Common::Point(40, 19 + 22 * i));
		}
		if (r.panel == Replay::kOptions) {
			_markerRenderer->fill(r.hover == Replay::kCount ? Gfx::Color(50, 106, 114, 255) : Gfx::Color(35, 61, 73, 255), Common::Point(530, 15), 72, 23);
			_rows[Replay::kPanelRows]->setText("Done");
			_rows[Replay::kPanelRows]->render(Common::Point(550, 19));
		}
	} else if (r.noticeTime && !r.clean) {
		_rows[Replay::kPanelRows]->setText(r.notice);
		const Common::Rect box = _rows[Replay::kPanelRows]->getRect();
		_rows[Replay::kPanelRows]->render(Common::Point(320 - box.width() / 2, 10));
	}
}

void GameWindow::drawMarkers() {
	_markerAge += StarkGlobal->getMillisecondsPerGameloop();
	if (_markerAge >= 100) {
		collectMarkers();
		_markerAge = 0;
	}

	const int radius = 5 + 2 * replay().value[Replay::kSize];
	const int opacity = replay().value[Replay::kOpacity];
	Common::Array<Common::Rect> occupied;
	for (const Marker &m : _markers) {
		_markerRenderer->render(_markerBitmap[opacity][m.color], m.p - Common::Point(radius, radius), 2 * radius, 2 * radius);
		occupied.push_back(Common::Rect::center(m.p.x, m.p.y, 2 * radius + 2, 2 * radius + 2));
	}
	if (!replay().value[Replay::kLabels] && !replay().value[Replay::kSeen])
		return;

	for (uint i = 0; i < _markers.size(); ++i) {
		const Marker &m = _markers[i];
		if (m.name.empty())
			continue;
		if (i >= _labels.size()) {
			auto *label = new VisualText(_gfx);
			label->setTargetWidth(144);
			label->setFont(FontProvider::kSmallFont);
			label->setColor(Gfx::Color(255, 246, 214));
			label->setBackgroundColor(Gfx::Color(19, 14, 10, 226));
			_labels.push_back(label);
		}
		VisualText *label = _labels[i];
		label->setText(m.name);
		const Common::Rect size = label->getRect();
		const int w = size.width(), h = size.height(), gap = radius + 3;
		if (w <= 0 || h <= 0 || h > 110 || w > 630)
			continue;
		Common::Point candidates[] = {
			Common::Point(m.p.x - w / 2, m.p.y - h - gap), Common::Point(m.p.x - w / 2, m.p.y + gap),
			Common::Point(m.p.x + gap, m.p.y - h / 2), Common::Point(m.p.x - w - gap, m.p.y - h / 2)};
		for (auto pos : candidates) {
			pos.x = CLIP<int>(pos.x, 2, Gfx::Driver::kGameViewportWidth - 2 - w);
			pos.y = CLIP<int>(pos.y, 2, Gfx::Driver::kGameViewportHeight - 2 - h);
			Common::Rect rect(pos.x - 1, pos.y - 1, pos.x + w + 1, pos.y + h + 1);
			bool freeSpace = true;
			for (const Common::Rect &used : occupied)
				if (used.intersects(rect)) {
					freeSpace = false;
					break;
				}
			if (!freeSpace)
				continue;
			label->render(pos);
			occupied.push_back(rect);
			break;
		}
	}
}

void GameWindow::onRender() {
	// List the items to render
	Resources::Location *location = StarkGlobal->getCurrent()->getLocation();
	_renderEntries = location->listRenderEntries();
	Gfx::LightEntryArray lightEntries = location->listLightEntries();

	// Render all the scene items
	Gfx::RenderEntryArray::iterator element = _renderEntries.begin();
	while (element != _renderEntries.end()) {
		// Draw the current element
		(*element)->render(lightEntries);

		// Go for the next one
		element++;
	}

	if (!StarkUserInterface->isInteractive() || _actionMenu->isVisible() || _inventory->isVisible())
		showHotspots(false);
	if (_showHotspots && !replay().clean)
		drawMarkers();

	if ((_displayExit || _showHotspots) && !replay().clean && replay().panel == Replay::kClosed) {
		Common::Array<Common::Point> exitPositions = StarkGameInterface->listExitPositions();

		for (uint i = 0; i < exitPositions.size(); ++i) {
			Common::Point pos = exitPositions[i];
			VisualImageXMG *exitImage = nullptr;

			if (pos.x < _exitLeftBoundary) {
				pos.x = _exitLeftBoundary;
				exitImage = _exitArrowLeft;
			} else if (pos.x > _exitRightBoundary) {
				pos.x = _exitRightBoundary;
				exitImage = _exitArrowRight;
			} else {
				exitImage = _exitArrow;
			}

			exitImage->render(pos, false);
		}
	}

	float fadeLevel = StarkScene->getFadeLevel();
	if ((1.0f - fadeLevel) > 0.00001f) {
		_fadeRenderer->render(fadeLevel);
	}
	drawPanel();
}

void GameWindow::onMouseMove(const Common::Point &pos) {
	_renderEntries = StarkGlobal->getCurrent()->getLocation()->listRenderEntries();

	if (!StarkUserInterface->isInteractive()) {
		_objectUnderCursor = nullptr;
		_cursor->setCursorType(Cursor::kPassive);
		_cursor->setMouseHint("");
		return;
	}

	int16 selectedInventoryItem = _inventory->getSelectedInventoryItem();
	int16 singlePossibleAction = -1;
	bool defaultAction = false;
	bool itemActive = false;

	checkObjectAtPos(pos, selectedInventoryItem, singlePossibleAction, defaultAction);

	if (selectedInventoryItem != -1 && !defaultAction) {
		VisualImageXMG *cursorImage = StarkGameInterface->getCursorImage(selectedInventoryItem);
		_cursor->setCursorImage(cursorImage);
		itemActive = singlePossibleAction == selectedInventoryItem;
	} else if (_objectUnderCursor) {
		switch (singlePossibleAction) {
			case -1:
				_cursor->setCursorType(Cursor::kActive);
				break;
			case Resources::PATTable::kActionLook:
				_cursor->setCursorType(Cursor::kEye);
				break;
			case Resources::PATTable::kActionTalk:
				_cursor->setCursorType(Cursor::kMouth);
				break;
			case Resources::PATTable::kActionUse:
				_cursor->setCursorType(Cursor::kHand);
				break;
			default:
				VisualImageXMG *cursorImage = StarkGameInterface->getCursorImage(singlePossibleAction);
				_cursor->setCursorImage(cursorImage);
				break;
		}
	} else {
		// Not an object
		_cursor->setCursorType(Cursor::kDefault);
	}
	_cursor->setItemActive(itemActive);

	Common::String mouseHint;
	if (_objectUnderCursor) {
		mouseHint = StarkGameInterface->getItemTitleAt(_objectUnderCursor, _objectRelativePosition);
	}
	_cursor->setMouseHint(mouseHint);
}

void GameWindow::onClick(const Common::Point &pos) {
	if (!StarkGlobal->getCurrent()) {
		return; // No level is loaded yet, interaction is impossible
	}

	if (!StarkUserInterface->isInteractive()) {
		StarkUserInterface->markInteractionDenied();
		return;
	}

	_actionMenu->close();

	int16 selectedInventoryItem = _inventory->getSelectedInventoryItem();
	int16 singlePossibleAction = -1;
	bool defaultAction;

	checkObjectAtPos(pos, selectedInventoryItem, singlePossibleAction, defaultAction);

	if (_objectUnderCursor) {
		if (singlePossibleAction != -1) {
			StarkGameInterface->itemDoActionAt(_objectUnderCursor, singlePossibleAction, _objectRelativePosition);
		} else if (selectedInventoryItem == -1) {
			_actionMenu->open(_objectUnderCursor, _objectRelativePosition);
		}
	} else {
		// The walk code expects unscaled absolute mouse coordinates
		StarkGameInterface->walkTo(_cursor->getMousePosition(true));
	}
}

void GameWindow::onRightClick(const Common::Point &pos) {
	if (!StarkUserInterface->isInteractive()) {
		return;
	}

	int16 selectedInventoryItem = _inventory->getSelectedInventoryItem();

	if (selectedInventoryItem == -1) {
		_inventory->open();
	} else {
		_inventory->setSelectedInventoryItem(-1);
	}
}

void GameWindow::onDoubleClick(const Common::Point &pos) {
	if (!StarkUserInterface->isInteractive()) {
		StarkUserInterface->markInteractionDenied();
		return;
	}

	if (StarkGameInterface->isAprilWalking()) {
		StarkGameInterface->setAprilRunning();
	}
}

void GameWindow::checkObjectAtPos(const Common::Point &pos, int16 selectedInventoryItem, int16 &singlePossibleAction, bool &isDefaultAction) {
	_objectUnderCursor = nullptr;
	singlePossibleAction = -1;
	isDefaultAction = false;

	Math::Ray ray = StarkScene->makeRayFromMouse(_cursor->getMousePosition(true));

	Common::Rect cursorRect;
	if (selectedInventoryItem != -1) {
		cursorRect = _cursor->getHotRectangle();
		cursorRect.translate(pos.x, pos.y);
	}

	// Render entries are sorted from the farthest to the camera to the nearest
	// Loop in reverse order
	for (int i = _renderEntries.size() - 1; i >= 0; i--) {
		if (_renderEntries[i]->containsPoint(pos, _objectRelativePosition, cursorRect)
		    || _renderEntries[i]->intersectRay(ray)) {
			_objectUnderCursor = _renderEntries[i]->getOwner();
			break;
		}
	}

	if (!_objectUnderCursor || !StarkGameInterface->itemHasActionAt(_objectUnderCursor, _objectRelativePosition, -1)) {
		// Only consider items with runnable scripts
		_objectUnderCursor = nullptr;
		return;
	}

	int32 defaultAction = StarkGameInterface->itemGetDefaultActionAt(_objectUnderCursor, _objectRelativePosition);
	if (defaultAction != -1) {
		// Use the default action if there is one
		singlePossibleAction = defaultAction;
		isDefaultAction = true;
	} else if (selectedInventoryItem != -1) {
		// Use the selected inventory item if there is one
		if (StarkGameInterface->itemHasActionAt(_objectUnderCursor, _objectRelativePosition, selectedInventoryItem)) {
			singlePossibleAction = selectedInventoryItem;
		}
	} else {
		// Otherwise, use stock actions
		Resources::ActionArray actionsPossible = StarkGameInterface->listStockActionsPossibleForObjectAt(
				_objectUnderCursor, _objectRelativePosition);

		if (actionsPossible.size() == 1) {
			singlePossibleAction = actionsPossible[0];
		}
	}
}

bool GameWindow::actionMenuVisible() const { return _actionMenu->isVisible(); }

void GameWindow::reset() {
	showHotspots(false);
	_markers.clear();
	replay().seen.clear();
	Resources::Sound::forgetLine();
	_renderEntries.clear();
	_objectUnderCursor = nullptr;
	_objectRelativePosition.x = 0;
	_objectRelativePosition.y = 0;
}

void GameWindow::onScreenChanged() {
	for (auto *text : _rows)
		text->reset();
	for (auto *label : _labels)
		label->reset();
	// May be called when resources have not been loaded
	if (!StarkGlobal->getCurrent()) {
		return;
	}

	Resources::Location *location = StarkGlobal->getCurrent()->getLocation();
	Common::Array<Resources::ImageText *> images = location->listChildrenRecursive<Resources::ImageText>(Resources::Image::kImageText);

	for (uint i = 0; i < images.size(); i++) {
		images[i]->resetVisual();
	}
}

} // End of namespace Stark
