"""v120 source-boundary checks (F1-F6 + touch menu); hardware unverified."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = lambda n: (root / 'src' / n).read_text(encoding='utf-8')
live, bridge, servo, emo = src('GeminiLiveProbe.cpp'), src('GeminiToolBridge.cpp'), src('ServoGestureController.cpp'), src('EmotionController.cpp')
# F4: a text turn resets the reaction flags like an opening mic does.
text = live.split('bool GeminiLiveProbe::requestTextTurn', 1)[1].split('pending_text_turn_ = true;', 1)[0]
assert 'resetReactionTurn();' in text
# F6: reaction timing ends still final holds early, never for Gemini's protected motions; center skips when home.
svc = live.split('void GeminiLiveProbe::serviceReactions()', 1)[1].split('void GeminiLiveProbe::finishTurn()', 1)[0]
assert 'tool_bridge_->reactionMotionBusy()' in svc and 'tool_bridge_->motionActive()' not in svc
fin = live.split('void GeminiLiveProbe::finishTurn()', 1)[1].split('void GeminiLiveProbe::receiveFragment', 1)[0]
assert 'waitBeforeListening(!reaction_queue_.empty(), tool_bridge_ && tool_bridge_->reactionMotionBusy())' in fin
tail = servo.split('bool ServoGestureController::endTailHoldIfStill', 1)[1].split('\n}\n', 1)[0]
assert 'protected_' in tail and 'ReactionPolicy::tailHoldDone(' in tail
assert 'lastIssueAt_ = now;' in servo
assert '!centerNeeded(at.x, at.y, 0, 120)' in bridge
# F3: the composed image face is pushed only when image, panel or overlay changed.
img = emo.split('bool EmotionController::renderImageFace', 1)[1].split('void EmotionController::renderFace()', 1)[0]
assert img.index('composedPanel == panelKey') < img.index('pic->pushSprite(&canvas, 0, 0);')
assert 'imageShown_ = -2;' in img
assert '++panelGeneration;' in src('ScreenImage.cpp')
print('v120 wiring passed (hardware unverified)')
