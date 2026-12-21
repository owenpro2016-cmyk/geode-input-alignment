#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>

using namespace geode::prelude;

namespace {
    std::string trim(std::string value) {
        auto first = value.find_first_not_of(" \\t\\r\\n");
        if (first == std::string::npos) return {};
        auto last = value.find_last_not_of(" \\t\\r\\n");
        return value.substr(first, last - first + 1);
    }

    void showMessage(std::string title, std::string message) {
        FLAlertLayer::create(title, message, "OK")->show();
    }

    void requestLayouts() {
        auto* mod = Mod::get();
        auto endpoint = trim(mod->getSettingValue<std::string>("api-endpoint"));
        auto prompt = trim(mod->getSettingValue<std::string>("prompt"));

        if (endpoint.empty()) {
            showMessage("AI Auto Layout", "Configure your HTTPS generation-service URL in Geode > Settings > AI Auto Layout. Keep the AI provider key on the server, never inside this mod.");
            return;
        }
        if (endpoint.rfind("https://", 0) != 0) {
            showMessage("AI Auto Layout", "For security, the generation service must use HTTPS.");
            return;
        }
        if (prompt.empty()) {
            showMessage("AI Auto Layout", "Write a layout description in the mod settings first.");
            return;
        }

        matjson::Value payload = matjson::Value::object();
        payload["prompt"] = prompt;
        payload["variants"] = 3;
        payload["variant_scope"] = "three_complete_independent_levels";
        payload["gameplay_only"] = true;
        payload["difficulty"] = mod->getSettingValue<std::string>("difficulty");
        payload["gamemode"] = mod->getSettingValue<std::string>("gamemode");
        payload["duration_seconds"] = static_cast<int>(mod->getSettingValue<int64_t>("duration-seconds"));
        payload["music_source"] = mod->getSettingValue<std::string>("music-source");
        payload["output_schema"] = "ai-auto-layout-v1";

        showMessage("AI Auto Layout", "Sending your request to the online generator...");

        auto request = web::WebRequest()
            .header("Content-Type", "application/json")
            .header("Accept", "application/json")
            .userAgent("AI-Auto-Layout-Geode/0.1.0")
            .timeout(std::chrono::seconds(90))
            .bodyJSON(payload)
            .post(endpoint);

        async::spawn(std::move(request), [](web::WebResponse response) {
            if (!response.ok()) {
                auto details = response.string().unwrapOr("No response body");
                showMessage("AI Auto Layout - Request failed",
                    fmt::format("HTTP {}\\n{}", response.code(), details.substr(0, 900)));
                return;
            }
            auto body = response.string().unwrapOr("");
            if (body.empty()) {
                showMessage("AI Auto Layout", "The service returned an empty response.");
                return;
            }
            showMessage("AI Auto Layout - Server response", body.substr(0, 1800));
        });
    }
}

class $modify(AIAutoLayoutEditor, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;
        auto label = CCLabelBMFont::create("AI", "bigFont.fnt");
        label->setScale(0.55f);
        auto button = CCMenuItemSpriteExtra::create(
            label, this, menu_selector(AIAutoLayoutEditor::onOpenAIGenerator)
        );
        auto menu = CCMenu::create();
        menu->addChild(button);
        menu->setPosition(CCPointZero);
        button->setPosition({34.f, 255.f});
        this->addChild(menu, 1000);
        return true;
    }

    void onOpenAIGenerator(CCObject*) {
        requestLayouts();
    }
};
