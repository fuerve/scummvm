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

#include "engines/stark/ui/world/gamewindow.h"
#include "engines/stark/scene.h"
#include "engines/stark/gfx/bitmap.h"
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
	// Draw a single shared high-resolution diamond. A dark rim keeps it legible on bright scenes.
	Graphics::Surface icon;
	icon.create(56, 56, Gfx::Driver::getRGBAPixelFormat());
	const uint32 rim = icon.format.ARGBToColor(240, 45, 24, 9);
	const uint32 light = icon.format.ARGBToColor(255, 255, 247, 198);
	const uint32 gold = icon.format.ARGBToColor(255, 255, 190, 55);
	for (int y = 0; y < icon.h; ++y) {
		for (int x = 0; x < icon.w; ++x) {
			const int d = ABS(2 * x - 55) + ABS(2 * y - 55);
			uint32 pixel = 0;
			if (d <= 8)
				pixel = light;
			else if (d <= 14 || (d >= 26 && d <= 54))
				pixel = (d >= 32 && d <= 46) ? (y < 28 ? light : gold) : rim;
			icon.setPixel(x, y, pixel);
		}
	}
	_markerBitmap = _gfx->createBitmap(&icon);
	_markerBitmap->setSamplingFilter(Gfx::Bitmap::kLinear);
	icon.free();
	_fadeRenderer = _gfx->createFadeRenderer();

	_exitArrow = StarkStaticProvider->getUIElement(StaticProvider::kExitArrow);
	_exitArrowLeft = StarkStaticProvider->getUIElement(StaticProvider::kExitArrowLeft);
	_exitArrowRight = StarkStaticProvider->getUIElement(StaticProvider::kExitArrowRight);

	_exitLeftBoundary = 5;
	_exitRightBoundary = Gfx::Driver::kGameViewportWidth - _exitArrowRight->getWidth() - 5;
}

GameWindow::~GameWindow() {
	delete _markerBitmap;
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

			// Try the centre first, then finer grids for concave or partly obscured targets.
			bool found = false;
			for (int n = 1; n <= 8 && !found; n *= 2) {
				for (int y = 0; y < n && !found; ++y) {
					for (int x = 0; x < n; ++x) {
						Common::Point p(region.left + (2 * x + 1) * region.width() / (2 * n),
										region.top + (2 * y + 1) * region.height() / (2 * n));
						if (markerHit(entry, i, p)) {
							_markers.push_back(p);
							found = true;
							break;
						}
					}
				}
			}
		}
	}
}

void GameWindow::drawMarkers() {
	_markerAge += StarkGlobal->getMillisecondsPerGameloop();
	if (_markerAge >= 100) {
		collectMarkers();
		_markerAge = 0;
	}
	for (const Common::Point &p : _markers)
		_markerRenderer->render(_markerBitmap, p - Common::Point(7, 7), 14, 14);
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
	if (_showHotspots)
		drawMarkers();

	if (_displayExit || _showHotspots) {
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

void GameWindow::reset() {
	showHotspots(false);
	_markers.clear();
	_renderEntries.clear();
	_objectUnderCursor = nullptr;
	_objectRelativePosition.x = 0;
	_objectRelativePosition.y = 0;
}

void GameWindow::onScreenChanged() {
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
