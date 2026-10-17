#pragma once

#include "RenderDevice/RenderDevice.h"
#include "Packages/Engine/Resources/Textures/UBitmap.h"
#include "GameWindow.h"
#include <filesystem>

class RenderSubsystem;
class UFont;

// Rebuild of the native front end in Harry Potter 2's Game.exe (WFrontEndDialog, Window.dll dialogs 152-165):
// the EA and WB splash screens, then the Main Menu / New Game / Load Game / Options pages, drawn with the
// bitmaps in Help\ and the text in Startup.int. The original started the engine afterwards with SAVESLOT=<n>
// and either PrivetDr.unr (new game) or -LOADGAME=0.
class HP2FrontEnd
{
public:
	enum class Action { None, NewGame, LoadGame, Quit };

	HP2FrontEnd(const std::filesystem::path& rootFolder);

	void Tick(float elapsed);
	void Draw(RenderSubsystem* render, int width, int height);
	void DrawLoadingScreen(RenderSubsystem* render, int width, int height);

	// Positions are in viewport pixels
	void MouseMove(float x, float y);
	void MouseDown(float x, float y);
	void MouseUp(float x, float y);
	void KeyDown(EInputKey key);
	void Press(int controlId) { Activate(controlId); } // For scripted tests (debugger "fe" command)

	Action GetAction() const { return action; }
	int GetSlot() const { return slot; }

	int SoundVolume = 200; // 0-255, applied by the engine when the front end closes
	int MusicVolume = 160;
	bool RunInWindow = false;
	bool NoSound = false;

private:
	struct Image
	{
		UnrealMipmap Mip;
		TextureInfo Info;
		bool Uploaded = false;
	};

	enum class Page { SplashEA, SplashWB, Main, NewGame, LoadGame, Options, Sound, Video };

	struct Widget
	{
		enum class Type { Button, SlotButton, Checkbox, Slider } type = Type::Button;
		float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; // dialog pixels
		std::string text;
		int id = 0;
		bool enabled = true;
		int* value = nullptr; // sliders (0-255)
		bool* checked = nullptr; // checkboxes
	};

	void SetPage(Page page);
	void Activate(int id);
	void LayoutPage();
	bool SlotUsed(int slotIndex) const;

	std::unique_ptr<Image> LoadImage(const std::string& filename);
	void DrawImage(RenderSubsystem* render, Image* image, float x, float y, float w, float h);
	void DrawText(RenderSubsystem* render, UFont* font, const std::string& text, float x, float y, float scale, vec4 color, bool center);
	float TextWidth(UFont* font, const std::string& text, float scale);
	std::string Text(const char* section, const char* key, const char* fallback);

	// Dialog units to dialog pixels (MS Sans Serif 8: 1.5 x 1.625 pixels per unit)
	static float DUX(int x) { return x * 1.5f; }
	static float DUY(int y) { return y * 1.625f; }

	std::filesystem::path rootFolder;
	Page page = Page::SplashEA;
	float pageTime = 0.0f;
	float splashTimes[2] = { 3.0f, 3.0f };

	Action action = Action::None;
	int slot = 1;

	Array<Widget> widgets;
	int hoverId = 0;
	int pressedId = 0;
	int dragSliderId = 0;

	// Layout of the current frame (viewport pixels)
	float originX = 0.0f, originY = 0.0f, scale = 1.0f;
	float mouseX = -1.0f, mouseY = -1.0f;

	std::unique_ptr<Image> splashEA, splashWB, loading, background, buttonUp, buttonDown, buttonDisabled;
	std::unique_ptr<Image> thumbUp, thumbDown, slider, sliderKnob, checkOn, checkOff;
	std::unique_ptr<Image> slotThumbs[6];
	UFont* buttonFont = nullptr;
	UFont* textFont = nullptr;

	uint64_t nextCacheID = 0xfffe'0000'0000'0000ULL;
};
