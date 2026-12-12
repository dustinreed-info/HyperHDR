#include <algorithm>
#include <cmath>
#include <QJsonArray>

#include <base/HyperHdrInstance.h>

// Blackborder includes
#include <blackborder/BlackBorderProcessor.h>

using namespace hyperhdr;

namespace
{
	// Preserve integer percentages; the detector validates the selectable grid.
	std::vector<int> readSubtitleScanlines(const QJsonValue& value)
	{
		const QJsonArray values = value.toArray();
		std::vector<int> positions;
		positions.reserve(values.size());
		for (const QJsonValue& position : values)
			if (position.isDouble() && position.toDouble() == position.toInt(-1))
				positions.push_back(position.toInt());
		return positions;
	}
}

BlackBorderProcessor::BlackBorderProcessor(HyperHdrInstance* hyperhdr, QObject* parent)
	: QObject(parent)
	, _enabled(false)
	, _unknownSwitchCnt(600)
	, _borderSwitchCnt(50)
	, _maxInconsistentCnt(10)
	, _blurRemoveCnt(1)
	, _detectionMode("default")
	, _borderDetector(nullptr)
	, _currentBorder({ true, -1, -1 })
	, _previousDetectedBorder({ true, -1, -1 })
	, _consistentCnt(0)
	, _inconsistentCnt(10)
	, _oldThreshold(-0.1)
	, _hardDisabled(false)
	, _userEnabled(false)
{
	connect(this, &BlackBorderProcessor::setNewComponentState, hyperhdr, &HyperHdrInstance::setNewComponentState);

	handleSettingsUpdate(settings::type::BLACKBORDER, hyperhdr->getSetting(settings::type::BLACKBORDER));

	connect(hyperhdr, &HyperHdrInstance::SignalInstanceSettingsChanged, this, &BlackBorderProcessor::handleSettingsUpdate);
	connect(hyperhdr, &HyperHdrInstance::SignalRequestComponent, this, &BlackBorderProcessor::handleCompStateChangeRequest);
}

BlackBorderProcessor::~BlackBorderProcessor()
{
	_borderDetector = nullptr;
}


void BlackBorderProcessor::handleCompStateChangeRequest(hyperhdr::Components component, bool enable)
{
	if (component == hyperhdr::COMP_BLACKBORDER)
	{
		_userEnabled = enable;
		if (enable)
		{
			// eg effects and probably other components don't want a BB, mimik a wrong comp state to the comp register
			if (!_hardDisabled)
				_enabled = enable;
		}
		else
		{
			_enabled = enable;
		}

		emit setNewComponentState(hyperhdr::COMP_BLACKBORDER, enable);
	}
}

void BlackBorderProcessor::setHardDisable(bool disable)
{
	if (disable)
	{
		_enabled = false;
	}
	else
	{
		// the user has the last word to enable
		if (_userEnabled)
			_enabled = true;
	}
	_hardDisabled = disable;
};

BlackBorder BlackBorderProcessor::getCurrentBorder() const
{
	return _currentBorder;
}

bool BlackBorderProcessor::enabled() const
{
	return _enabled;
}

void BlackBorderProcessor::setEnabled(bool enable)
{
	_enabled = enable;
}

void BlackBorderProcessor::reset()
{
	_holdCropUntil = {};
	_fullFrames = 0;
	_currentBorder = _previousDetectedBorder = _detected = BlackBorder{true, -1, -1};
	_consistentCnt = 0;
	_inconsistentCnt = _maxInconsistentCnt;
}

bool BlackBorderProcessor::updateBorder(const BlackBorder& newDetectedBorder)
{
	// Helper: check if newDetectedBorder expands the active video area (shrinks any currently cropped edge)
	const auto isUncropping = [&](const BlackBorder& candidate) -> bool {
		if (_currentBorder.unknown || candidate.unknown)
			return false;
		return candidate.effectiveTop() < _currentBorder.effectiveTop()
			|| candidate.effectiveBottom() < _currentBorder.effectiveBottom()
			|| candidate.effectiveLeft() < _currentBorder.effectiveLeft()
			|| candidate.effectiveRight() < _currentBorder.effectiveRight();
	};
	// Use 4-frame instant uncrop for symmetric aspect expansions (e.g. IMAX top+bottom or 4:3->16:9 left+right)
	// or unopposed asymmetric bars; require 15 frames if only one side shrinks against a locked opposite bar (>8px)
	// so movie subtitles or volume OSDs in a letterbox bar never cause false uncrop flicker.
	const auto requiredUncropCnt = [&](const BlackBorder& candidate) -> unsigned {
		constexpr int LOCKED_OPPOSITE_BAR = 8;
		const unsigned fastCnt = std::min<unsigned>(_borderSwitchCnt, 4U);
		const unsigned singleEdgeCnt = std::min<unsigned>(_borderSwitchCnt, 15U);
		const bool topShrank = candidate.effectiveTop() < _currentBorder.effectiveTop();
		const bool botShrank = candidate.effectiveBottom() < _currentBorder.effectiveBottom();
		const bool leftShrank = candidate.effectiveLeft() < _currentBorder.effectiveLeft();
		const bool rightShrank = candidate.effectiveRight() < _currentBorder.effectiveRight();
		if ((topShrank && botShrank) || (leftShrank && rightShrank))
			return fastCnt;
		if ((topShrank && _currentBorder.effectiveBottom() <= LOCKED_OPPOSITE_BAR)
			|| (botShrank && _currentBorder.effectiveTop() <= LOCKED_OPPOSITE_BAR)
			|| (leftShrank && _currentBorder.effectiveRight() <= LOCKED_OPPOSITE_BAR)
			|| (rightShrank && _currentBorder.effectiveLeft() <= LOCKED_OPPOSITE_BAR))
			return fastCnt;
		return singleEdgeCnt;
	};

	// A lock belongs to four specific edges. Sharing a streak between
	// unrelated crops on the same axis can latch an isolated bad minimum.
	if (_detectionMode == "subtitle" && !newDetectedBorder.unknown)
	{
		const auto& next = newDetectedBorder;
		const bool expanding = isUncropping(next);
		const bool fastFull = _fullFrames >= 3 && expanding;
		const auto near = [](int a, int b) {
			return a == b || (a > 0 && b > 0 && std::abs(a - b) <= 2);
		};
		auto& pending = _previousDetectedBorder;
		const bool agrees = !pending.unknown && next.portrait == pending.portrait
			&& near(next.topSize, pending.topSize) && near(next.bottomSize, pending.bottomSize)
			&& near(next.leftSize, pending.leftSize) && near(next.rightSize, pending.rightSize);
		if (next == _currentBorder)
		{
			// A single clean frame cancels a tentative expansion. Allow
			// brief gaps in the evidence for a new inward crop.
			if (pending == _currentBorder || isUncropping(pending) || ++_inconsistentCnt > _maxInconsistentCnt)
			{
				pending = _currentBorder;
				_consistentCnt = _inconsistentCnt = 0;
			}
			return false;
		}
		if (!agrees || isUncropping(pending) != expanding)
		{
			pending = next;
			_consistentCnt = _inconsistentCnt = 0;
		}
		// Count gaps over this entire acquisition. Otherwise an isolated
		// shadow recurring once every few frames can eventually win.
		++_consistentCnt;
		const unsigned needed = expanding ? requiredUncropCnt(next) : _borderSwitchCnt;
		if (!_currentBorder.unknown && !fastFull && _consistentCnt < needed) return false;
		_currentBorder = pending;
		_consistentCnt = _inconsistentCnt = 0;
		return true;
	}

	if (newDetectedBorder == _previousDetectedBorder)
	{
		++_consistentCnt;
		_inconsistentCnt = 0;
	}
	else if (isUncropping(newDetectedBorder))
	{
		// Bright content appeared inside a previously cropped bar (e.g. IMAX aspect switch):
		// start a fast-uncrop streak immediately instead of letting _maxInconsistentCnt swallow it.
		// Alternating single-edge overlays never constitute a symmetric expansion.
		auto shrinkingEdges = [&](const BlackBorder& b) {
			return (b.effectiveTop() < _currentBorder.effectiveTop())
				| ((b.effectiveBottom() < _currentBorder.effectiveBottom()) << 1)
				| ((b.effectiveLeft() < _currentBorder.effectiveLeft()) << 2)
				| ((b.effectiveRight() < _currentBorder.effectiveRight()) << 3);
		};
		if (!isUncropping(_previousDetectedBorder) || shrinkingEdges(newDetectedBorder) != shrinkingEdges(_previousDetectedBorder))
		{
			_previousDetectedBorder = newDetectedBorder;
			_consistentCnt = 1;
			_inconsistentCnt = 0;
		}
		else
		{
			// Track the tightest (smallest) uncropped edge during the fast streak.
			_previousDetectedBorder.topSize = std::min(_previousDetectedBorder.effectiveTop(), newDetectedBorder.effectiveTop());
			_previousDetectedBorder.bottomSize = std::min(_previousDetectedBorder.effectiveBottom(), newDetectedBorder.effectiveBottom());
			_previousDetectedBorder.leftSize = std::min(_previousDetectedBorder.effectiveLeft(), newDetectedBorder.effectiveLeft());
			_previousDetectedBorder.rightSize = std::min(_previousDetectedBorder.effectiveRight(), newDetectedBorder.effectiveRight());
			_previousDetectedBorder.horizontalSize = std::min(_previousDetectedBorder.topSize, _previousDetectedBorder.bottomSize);
			_previousDetectedBorder.verticalSize = std::min(_previousDetectedBorder.leftSize, _previousDetectedBorder.rightSize);
			++_consistentCnt;
			_inconsistentCnt = 0;
		}
	}
	else
	{
		++_inconsistentCnt;
		if (_inconsistentCnt <= _maxInconsistentCnt)// only few inconsistent frames
		{
			//discard the newDetectedBorder -> keep the consistent count for previousDetectedBorder
			return false;
		}
		// the inconsistency threshold is reached
		// -> give the newDetectedBorder a chance to proof that its consistent
		_previousDetectedBorder = newDetectedBorder;
		_consistentCnt = 0;
	}

	// check if there is a change
	if (_currentBorder == _previousDetectedBorder)
	{
		// No change required
		_inconsistentCnt = 0; // we have found a consistent border -> reset _inconsistentCnt
		return false;
	}

	bool borderChanged = false;
	if (_previousDetectedBorder.unknown)
	{
		// apply the unknown border if we consistently can't determine a border
		if (_consistentCnt >= _unknownSwitchCnt)
		{
			_currentBorder = _previousDetectedBorder;
			borderChanged = true;
		}
	}
	else
	{
		// Expand active video quickly on bright-edge uncrop; keep full hysteresis when shrinking into black.
		const unsigned neededCnt = isUncropping(_previousDetectedBorder) ? requiredUncropCnt(_previousDetectedBorder) : _borderSwitchCnt;
		if (_currentBorder.unknown || _consistentCnt >= neededCnt)
		{
			_currentBorder = _previousDetectedBorder;
			borderChanged = true;
		}
	}

	return borderChanged;
}

bool BlackBorderProcessor::process(const Image<ColorRgb>& image)
{
	// get the border for the single image
	BlackBorder imageBorder{true, 0, 0};
	imageBorder.horizontalSize = 0;
	imageBorder.verticalSize = 0;

	if (!enabled())
	{
		imageBorder.unknown = true;
		_currentBorder = imageBorder;
		return true;
	}

	if (_borderDetector == nullptr)
		return false;

	if (_detectionMode == "default") {
		imageBorder = _borderDetector->process(image);
	}
	else if (_detectionMode == "classic") {
		imageBorder = _borderDetector->process_classic(image);
	}
	else if (_detectionMode == "osd") {
		imageBorder = _borderDetector->process_osd(image);
	}
	else if (_detectionMode == "letterbox") {
		imageBorder = _borderDetector->process_letterbox(image);
	}
	else if (_detectionMode == "subtitle") {
		imageBorder = _borderDetector->process_subtitle(image);
		_detected = imageBorder;
		// A frame too dark to measure does not contradict known bars: keep the crop instead of
		// counting towards an unknown border, so dark scenes don't expose subtitles in the bar.
		if (imageBorder.unknown && !_currentBorder.unknown)
		{
			_fullFrames = 0;
			if (++_inconsistentCnt > _maxInconsistentCnt)
			{
				_previousDetectedBorder = _currentBorder;
				_consistentCnt = _inconsistentCnt = 0;
			}
			if (_borderDetector->isDarkFrame(image))
			{
				// Shadows can look like new bars as the picture fades back in.
				// Drop pre-fade evidence and time the hold independently of frame rate.
				_holdCropUntil = Clock::now() + std::chrono::milliseconds(750);
				_previousDetectedBorder = _currentBorder;
				_consistentCnt = _inconsistentCnt = 0;
			}
			return false;
		}
	}
	if (_detectionMode != "subtitle") _detected = imageBorder;
	if (_detectionMode == "subtitle" && !imageBorder.unknown)
	{
		const auto raw = [&](int n) { return n > 0 ? std::max(0, n - int(_blurRemoveCnt)) : 0; };
		const BlackBorder previous{_currentBorder.unknown, 0, 0, raw(_currentBorder.effectiveTop()),
			raw(_currentBorder.effectiveBottom()), raw(_currentBorder.effectiveLeft()), raw(_currentBorder.effectiveRight()),
			_currentBorder.portrait};
		bool full = false;
		imageBorder = _borderDetector->confirmEdges(image, imageBorder, previous, full);
		_fullFrames = full ? std::min(3U, _fullFrames + 1) : 0;
		if (imageBorder.bottomSize >= previous.bottomSize && imageBorder.topSize < previous.topSize &&
			_borderDetector->detachedBand(image, false, imageBorder.topSize, previous.topSize, imageBorder))
			imageBorder.topSize = previous.topSize;
		if (imageBorder.topSize >= previous.topSize && imageBorder.bottomSize < previous.bottomSize &&
			_borderDetector->detachedBand(image, true, imageBorder.bottomSize, previous.bottomSize, imageBorder))
			imageBorder.bottomSize = previous.bottomSize;
	}
	// Normalize explicit 4-side sizes and add blur removal independently per active side
	if (!imageBorder.unknown)
	{
		int top = imageBorder.effectiveTop();
		int bottom = imageBorder.effectiveBottom();
		int left = imageBorder.effectiveLeft();
		int right = imageBorder.effectiveRight();
		// A large configured blur margin must still leave a valid picture.
		auto addMargin = [&](int& a, int& b, int size) {
			const int edges = (a > 0) + (b > 0);
			if (!edges) return;
			const int margin = std::min(int(_blurRemoveCnt), (size - 1 - a - b) / edges);
			if (a > 0) a += margin;
			if (b > 0) b += margin;
		};
		addMargin(top, bottom, image.height());
		addMargin(left, right, image.width());
		if (_detectionMode == "subtitle" && !_currentBorder.unknown)
		{
			// A shrinking edge must never fast-track a new crop on another edge.
			// Expand first, then require a stable measurement for new bars.
			const bool expanding = top < _currentBorder.effectiveTop() || bottom < _currentBorder.effectiveBottom()
				|| left < _currentBorder.effectiveLeft() || right < _currentBorder.effectiveRight();
			if (expanding || Clock::now() < _holdCropUntil)
			{
				if (left > _currentBorder.effectiveLeft() || right > _currentBorder.effectiveRight())
					imageBorder.portrait = _currentBorder.portrait;
				top = std::min(top, _currentBorder.effectiveTop());
				bottom = std::min(bottom, _currentBorder.effectiveBottom());
				left = std::min(left, _currentBorder.effectiveLeft());
				right = std::min(right, _currentBorder.effectiveRight());
			}
		}
		imageBorder.topSize = top;
		imageBorder.bottomSize = bottom;
		imageBorder.leftSize = left;
		imageBorder.rightSize = right;
		imageBorder.horizontalSize = std::min(top, bottom);
		imageBorder.verticalSize = std::min(left, right);
	}

	const bool borderUpdated = updateBorder(imageBorder);

	return borderUpdated;
}

void BlackBorderProcessor::handleSettingsUpdate(settings::type type, const QJsonDocument& config)
{
	if (type == settings::type::BLACKBORDER)
	{
		const QJsonObject& obj = config.object();
		_unknownSwitchCnt = obj["unknownFrameCnt"].toInt(600);
		_borderSwitchCnt = obj["borderFrameCnt"].toInt(50);
		_maxInconsistentCnt = obj["maxInconsistentCnt"].toInt(10);
		_blurRemoveCnt = obj["blurRemoveCnt"].toInt(1);
		_detectionMode = obj["mode"].toString("default");
		const double newThreshold = obj["threshold"].toDouble(5.0) / 100.0;

		if (_oldThreshold != newThreshold || !_borderDetector)
		{
			_oldThreshold = newThreshold;

			_borderDetector = std::make_unique<BlackBorderDetector>(newThreshold);
		}
		_borderDetector->setSubtitleScanlines(readSubtitleScanlines(obj["subtitleTopScanlines"]), readSubtitleScanlines(obj["subtitleBottomScanlines"]));

		Info("BLACKBORDER", "Set mode to: {:s}", (_detectionMode));

		// eval the comp state
		handleCompStateChangeRequest(hyperhdr::COMP_BLACKBORDER, obj["enable"].toBool(true));
	}
}
