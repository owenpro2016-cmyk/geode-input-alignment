#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "input_engine.hpp"
#include <algorithm>
#include <string>
using namespace geode::prelude;
namespace {
void flushPending(GJBaseGameLayer* layer, ia::InputEngine& engine) {
 if (engine.empty()) return;
 auto& stats=ia::runtimeStats();
 auto events=engine.drain();
 engine.setDispatching(true);
 for (const auto& edge:events) {
  layer->handleButton(edge.down,edge.button,edge.player1);
  ++stats.delivered;
 }
 engine.setDispatching(false);
 ++stats.flushes;
 if (Mod::get()->getSettingValue<bool>("log-buffer-events"))
  log::info("[Input Alignment] physics flush: {} edges; delivered={}",events.size(),stats.delivered);
}
}
class $modify(InputAlignmentLayer,GJBaseGameLayer) {
 struct Fields { ia::InputEngine engine; uint64_t updateIndex=0; };
 void handleButton(bool down,int button,bool isPlayer1) {
  auto* mod=Mod::get(); auto& stats=ia::runtimeStats();
  if (m_fields->engine.isDispatching()) { GJBaseGameLayer::handleButton(down,button,isPlayer1); return; }
  if (!mod->getSettingValue<bool>("enabled")) {
   GJBaseGameLayer::handleButton(down,button,isPlayer1); ++stats.delivered; return;
  }
  const auto configuredLimit=mod->getSettingValue<int64_t>("max-queued-edges");
  const auto limit=static_cast<size_t>(std::max<int64_t>(8,configuredLimit));
  if (m_fields->engine.isFull(limit)) {
   ++stats.overflows;
   if (mod->getSettingValue<bool>("flush-on-overflow")) flushPending(this,m_fields->engine);
   else { GJBaseGameLayer::handleButton(down,button,isPlayer1); ++stats.delivered; return; }
  }
  m_fields->engine.enqueue({down,button,isPlayer1},m_fields->updateIndex);
  stats.peakQueue=std::max(stats.peakQueue,m_fields->engine.size());
 }
 // Verified 2.2091 physics-command callback, not the render/update callback.
 void processCommands(float dt,bool isHalfTick,bool isLastTick) {
  auto& stats=ia::runtimeStats();
  ++stats.physicsCalls; stats.lastPhysicsDelta=dt;
  stats.lastWasHalfTick=isHalfTick; stats.lastWasLastTick=isLastTick;
  if (isHalfTick) ++stats.halfTickCalls; else ++stats.fullTickCalls;
  const bool waitForFullTick=Mod::get()->getSettingValue<bool>("wait-for-full-tick");
  if (!waitForFullTick || !isHalfTick) flushPending(this,m_fields->engine);
  GJBaseGameLayer::processCommands(dt,isHalfTick,isLastTick);
 }
 void update(float dt) {
  auto& stats=ia::runtimeStats();
  ++m_fields->updateIndex; ++stats.updateCount; stats.lastDelta=dt;
  GJBaseGameLayer::update(dt);
 }
};
class $modify(InputAlignmentPlayLayer,PlayLayer) {
 bool init(GJGameLevel* level,bool dontCreateObjects) {
  if (!PlayLayer::init(level,dontCreateObjects)) return false;
  if (Mod::get()->getSettingValue<bool>("show-floating-button")) addFloatingButton();
  return true;
 }
 void addFloatingButton() {
  auto* menu=CCMenu::create(); if (!menu) return;
  menu->setID("input-alignment-floating-menu"_spr); menu->setPosition(ccp(0,0));
  auto* sprite=CCSprite::createWithSpriteFrameName("GJ_infoIcon_001.png"); if (!sprite) return;
  sprite->setColor(ccc3(80,220,255)); sprite->setScale(0.62f);
  auto* button=CCMenuItemSpriteExtra::create(sprite,this,menu_selector(InputAlignmentPlayLayer::onInputAlignmentButton));
  if (!button) return;
  button->setID("input-alignment-floating-button"_spr);
  const auto winSize=CCDirector::get()->getWinSize();
  button->setPosition(ccp(winSize.width-31.f,winSize.height*0.56f));
  menu->addChild(button); this->addChild(menu,9999);
 }
 void onInputAlignmentButton(CCObject*) {
  auto* mod=Mod::get(); const auto& stats=ia::runtimeStats();
  std::string body=fmt::format(
   "Buffering: <co>{}</c>\nMaximum queued edges: {}\nWait for full tick: {}\nFlush on overflow: {}",
   mod->getSettingValue<bool>("enabled")?"ENABLED":"DISABLED",
   mod->getSettingValue<int64_t>("max-queued-edges"),
   mod->getSettingValue<bool>("wait-for-full-tick")?"ON":"OFF",
   mod->getSettingValue<bool>("flush-on-overflow")?"ON":"OFF");
  if (mod->getSettingValue<bool>("show-runtime-stats")) body+=fmt::format(
   "\n\n<cy>Physics diagnostics</c>\nCaptured edges: {}\nDelivered edges: {}\nQueue flushes: {}\nQueue overflows: {}\nPeak queue depth: {}\nPhysics command calls: {}\nHalf-tick calls: {}\nFull-tick calls: {}\nLast physics dt: {:.6f} s\nLast call half-tick: {}\nLast call last-tick: {}\nRender/update calls: {}\nLast update dt: {:.6f} s",
   stats.captured,stats.delivered,stats.flushes,stats.overflows,stats.peakQueue,
   stats.physicsCalls,stats.halfTickCalls,stats.fullTickCalls,stats.lastPhysicsDelta,
   stats.lastWasHalfTick?"yes":"no",stats.lastWasLastTick?"yes":"no",stats.updateCount,stats.lastDelta);
  body+="\n\n<cy>Replay point: processCommands()</c>\n<cr>Physics-command callback alignment; not arbitrary sub-tick timestamps.</c>";
  FLAlertLayer::create("Input Alignment",body.c_str(),"Close")->show();
 }
};
