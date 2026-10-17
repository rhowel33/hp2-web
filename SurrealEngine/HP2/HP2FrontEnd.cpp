
#include "Precomp.h"
#include "HP2FrontEnd.h"
#include "Engine.h"
#include "Render/RenderSubsystem.h"
#include "Package/PackageManager.h"
#include "Package/Package.h"
#include "Packages/Engine/Resources/UFont.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include "Packages/Engine/USurrealClient.h"
#include "Packages/Engine/Subsystems/USurrealAudioDevice.h"
#include "Utils/File.h"
#include "Utils/Logger.h"

namespace fs = std::filesystem;

namespace
{
	// Control ids from the original dialogs in Window.dll
	enum
	{
		ID_Back = 3007, ID_Ok = 3000,
		ID_NewGame = 3021, ID_LoadGame = 3020, ID_Options = 3019,
		ID_Slot1 = 3001, // .. 3006
		ID_Video = 3024, ID_Sound = 3025, ID_Joystick = 3023,
		ID_NoSound = 1154, ID_SoundVolume = 1128, ID_MusicVolume = 1129,
		ID_Window = 1121
	};

	constexpr float DialogWidth = 480.0f; // Dialog 152 is 320x342 dialog units
	constexpr float DialogHeight = 556.0f;
}

HP2FrontEnd::HP2FrontEnd(const fs::path& rootFolder) : rootFolder(rootFolder)
{
	splashTimes[0] = (float)std::atof(engine->packages->GetIniValue("system", "FrontEnd", "EASplashWaitTime", "3").c_str());
	splashTimes[1] = (float)std::atof(engine->packages->GetIniValue("system", "FrontEnd", "WBSplashWaitTime", "3").c_str());

	std::string language = engine->packages->GetIniValue("system", "Engine.Engine", "Language", "int");

	splashEA = LoadImage("EALogo1.bmp");
	splashWB = LoadImage("WBLegal.bmp");
	loading = LoadImage("splash" + language + ".bmp");
	if (!loading)
		loading = LoadImage("splashint.bmp");
	background = LoadImage("Background.bmp");
	buttonUp = LoadImage("buttonUp.bmp");
	buttonDown = LoadImage("buttonDown.bmp");
	buttonDisabled = LoadImage("buttonDisabled.bmp");
	thumbUp = LoadImage("buttonThumbUp.bmp");
	thumbDown = LoadImage("buttonThumbDown.bmp");
	slider = LoadImage("HP2Slider.bmp");
	sliderKnob = LoadImage("HP2SliderKnob.bmp");
	checkOn = LoadImage("CheckBoxOn.bmp");
	checkOff = LoadImage("CheckBoxOff.bmp");

	// The original used Windows fonts; HP2's UWindow Tahoma bitmap fonts are the closest match
	auto findFont = [](const char* package, const char* name) -> UFont* {
		try { return UObject::Cast<UFont>(engine->packages->GetPackage(package)->GetUObject("Font", name)); }
		catch (...) { return nullptr; }
	};
	buttonFont = findFont("UWindowFonts", "TahomaB20");
	textFont = findFont("UWindowFonts", "Tahoma20");
	if (!buttonFont)
		buttonFont = findFont("HGame", "MedInkFont");
	if (!textFont)
		textFont = buttonFont;

	SoundVolume = engine->audiodev->SoundVolume;
	MusicVolume = engine->audiodev->MusicVolume;
	RunInWindow = !engine->client->StartupFullscreen;

	SetPage(Page::SplashEA);
}

void HP2FrontEnd::Tick(float elapsed)
{
	pageTime += elapsed;
	if (page == Page::SplashEA && (pageTime >= splashTimes[0] || !splashEA))
		SetPage(Page::SplashWB);
	else if (page == Page::SplashWB && (pageTime >= splashTimes[1] || !splashWB))
		SetPage(Page::Main);
}

void HP2FrontEnd::SetPage(Page newPage)
{
	static const char* names[] = { "EA splash", "WB splash", "main menu", "new game", "load game", "options", "sound", "video" };
	LogMessage(std::string("HP2 front end: ") + names[(int)newPage]);
	page = newPage;
	pageTime = 0.0f;
	hoverId = 0;
	pressedId = 0;
	dragSliderId = 0;
	LayoutPage();
}

bool HP2FrontEnd::SlotUsed(int slotIndex) const
{
	// Like the original: each slot is a folder, and the save inside it is always Save0.usa
	return fs::exists(rootFolder / "Save" / ("Slot" + std::to_string(slotIndex + 1)) / "Save0.usa");
}

void HP2FrontEnd::LayoutPage()
{
	widgets.clear();

	auto button = [&](int id, int x, int y, int w, int h, std::string text, bool enabled = true) {
		Widget widget;
		widget.type = Widget::Type::Button;
		widget.id = id;
		widget.x = DUX(x); widget.y = DUY(y); widget.w = DUX(w); widget.h = DUY(h);
		widget.text = std::move(text);
		widget.enabled = enabled;
		widgets.push_back(widget);
	};

	switch (page)
	{
	case Page::Main:
		button(ID_NewGame, 40, 124, 85, 38, Text("IDDIALOG_FrontEndPageMainMenu", "IDC_NewGame", "New Game"));
		button(ID_LoadGame, 40, 166, 85, 38, Text("IDDIALOG_FrontEndPageMainMenu", "IDC_LoadGame", "Load Game"));
		button(ID_Options, 40, 208, 85, 38, Text("IDDIALOG_FrontEndPageMainMenu", "IDC_Options", "Options"));
		button(ID_Back, 64, 252, 85, 38, "Exit");
		break;

	case Page::NewGame:
	case Page::LoadGame:
	{
		static const int pos[6][4] = { { 24, 124, 81, 57 }, { 120, 124, 80, 57 }, { 215, 124, 82, 57 }, { 24, 190, 81, 57 }, { 120, 190, 80, 57 }, { 215, 190, 82, 57 } };
		const char* section = page == Page::NewGame ? "IDDIALOG_FrontEndPageNewGame" : "IDDIALOG_FrontEndPageLoadGame";
		for (int i = 0; i < 6; i++)
		{
			bool used = SlotUsed(i);
			Widget widget;
			widget.type = Widget::Type::SlotButton;
			widget.id = ID_Slot1 + i;
			widget.x = DUX(pos[i][0]); widget.y = DUY(pos[i][1]); widget.w = DUX(pos[i][2]); widget.h = DUY(pos[i][3]);
			widget.text = "Slot " + std::to_string(i + 1) + " - " + (used ? Text(section, "IDC_SlotUsed", "Used") : Text(section, "IDC_SlotEmpty", "Empty"));
			widget.enabled = page == Page::NewGame || used;
			widgets.push_back(widget);

			slotThumbs[i].reset();
			if (used)
				slotThumbs[i] = LoadImage((fs::path("..") / "Save" / ("Slot" + std::to_string(i + 1)) / "Save0.bmp").string());
		}
		button(ID_Back, 64, 252, 85, 38, "Back");
		break;
	}

	case Page::Options:
		button(ID_Video, 40, 124, 85, 38, Text("IDDIALOG_FrontEndPageConfig", "IDC_VideoConfig", "Video"));
		button(ID_Sound, 40, 166, 85, 38, Text("IDDIALOG_FrontEndPageConfig", "IDC_SoundConfig", "Sound"));
		button(ID_Joystick, 40, 208, 85, 38, Text("IDDIALOG_FrontEndPageConfig", "IDC_JoystickConfig", "Joystick"), false);
		button(ID_Back, 64, 252, 85, 38, "Back");
		break;

	case Page::Sound:
	{
		Widget check;
		check.type = Widget::Type::Checkbox;
		check.id = ID_NoSound;
		check.x = DUX(34); check.y = DUY(142); check.w = DUX(198); check.h = DUY(8);
		check.text = Text("IDDIALOG_FrontEndPageConfigSound", "IDC_NoSound", "Disable all sound");
		check.checked = &NoSound;
		widgets.push_back(check);

		Widget sound;
		sound.type = Widget::Type::Slider;
		sound.id = ID_SoundVolume;
		sound.x = DUX(40); sound.y = DUY(182); sound.w = DUX(139); sound.h = DUY(15);
		sound.text = Text("IDDIALOG_FrontEndPageConfigSound", "IDC_SoundVolume", "Sound Volume");
		sound.value = &SoundVolume;
		widgets.push_back(sound);

		Widget music = sound;
		music.id = ID_MusicVolume;
		music.y = DUY(220);
		music.text = Text("IDDIALOG_FrontEndPageConfigSound", "IDC_MusicVolume", "Music Volume");
		music.value = &MusicVolume;
		widgets.push_back(music);

		button(ID_Back, 64, 252, 85, 38, "Back");
		button(ID_Ok, 171, 252, 85, 38, "Ok");
		break;
	}

	case Page::Video:
	{
		Widget check;
		check.type = Widget::Type::Checkbox;
		check.id = ID_Window;
		check.x = DUX(40); check.y = DUY(227); check.w = DUX(243); check.h = DUY(10);
		check.text = Text("IDDIALOG_FrontEndPageConfigVideo", "IDC_Window", "Run the game in a window (rather than fullscreen)");
		check.checked = &RunInWindow;
		widgets.push_back(check);

		button(ID_Back, 64, 252, 85, 38, "Back");
		button(ID_Ok, 171, 252, 85, 38, "Ok");
		break;
	}

	default:
		break;
	}
}

void HP2FrontEnd::Activate(int id)
{
	switch (page)
	{
	case Page::Main:
		if (id == ID_NewGame) SetPage(Page::NewGame);
		else if (id == ID_LoadGame) SetPage(Page::LoadGame);
		else if (id == ID_Options) SetPage(Page::Options);
		else if (id == ID_Back) action = Action::Quit;
		break;

	case Page::NewGame:
	case Page::LoadGame:
		if (id >= ID_Slot1 && id < ID_Slot1 + 6)
		{
			slot = id - ID_Slot1 + 1;
			action = page == Page::NewGame ? Action::NewGame : Action::LoadGame;
			LogMessage(std::string("HP2 front end: ") + (action == Action::NewGame ? "new game" : "load game") + " in slot " + std::to_string(slot));
		}
		else if (id == ID_Back)
		{
			SetPage(Page::Main);
		}
		break;

	case Page::Options:
		if (id == ID_Video) SetPage(Page::Video);
		else if (id == ID_Sound) SetPage(Page::Sound);
		else if (id == ID_Back) SetPage(Page::Main);
		break;

	case Page::Sound:
	case Page::Video:
		if (id == ID_Back || id == ID_Ok) SetPage(Page::Options);
		break;

	default:
		break;
	}
}

void HP2FrontEnd::MouseMove(float x, float y)
{
	mouseX = x;
	mouseY = y;
	float dx = (x - originX) / scale;
	float dy = (y - originY) / scale;

	hoverId = 0;
	for (const Widget& widget : widgets)
	{
		if (widget.enabled && dx >= widget.x && dx < widget.x + widget.w && dy >= widget.y && dy < widget.y + widget.h)
			hoverId = widget.id;

		if (dragSliderId == widget.id && widget.value)
		{
			float knobWidth = sliderKnob ? (float)sliderKnob->Mip.Width : 11.0f;
			float t = (dx - widget.x - knobWidth * 0.5f) / std::max(widget.w - knobWidth, 1.0f);
			*widget.value = (int)std::round(std::clamp(t, 0.0f, 1.0f) * 255.0f);
		}
	}
}

void HP2FrontEnd::MouseDown(float x, float y)
{
	if (page == Page::SplashEA || page == Page::SplashWB)
	{
		SetPage(page == Page::SplashEA ? Page::SplashWB : Page::Main);
		return;
	}

	MouseMove(x, y);
	pressedId = hoverId;
	for (const Widget& widget : widgets)
	{
		if (widget.id == pressedId && widget.type == Widget::Type::Slider)
		{
			dragSliderId = widget.id;
			MouseMove(x, y);
		}
	}
}

void HP2FrontEnd::MouseUp(float x, float y)
{
	MouseMove(x, y);
	int clicked = (pressedId != 0 && pressedId == hoverId && dragSliderId == 0) ? pressedId : 0;
	pressedId = 0;
	dragSliderId = 0;
	if (!clicked)
		return;

	for (Widget& widget : widgets)
	{
		if (widget.id == clicked && widget.checked)
		{
			*widget.checked = !*widget.checked;
			return;
		}
	}
	Activate(clicked);
}

void HP2FrontEnd::KeyDown(EInputKey key)
{
	if (page == Page::SplashEA || page == Page::SplashWB)
	{
		SetPage(page == Page::SplashEA ? Page::SplashWB : Page::Main);
		return;
	}

	if (key == IK_Escape)
	{
		Activate(ID_Back);
	}
	else if (key == IK_Enter)
	{
		for (const Widget& widget : widgets)
		{
			if (widget.id == ID_Ok)
			{
				Activate(ID_Ok);
				return;
			}
		}
		if (hoverId)
			Activate(hoverId);
	}
}

void HP2FrontEnd::Draw(RenderSubsystem* render, int width, int height)
{
	if (page == Page::SplashEA || page == Page::SplashWB)
	{
		Image* splash = page == Page::SplashEA ? splashEA.get() : splashWB.get();
		if (splash) // 640x480: fills the 4:3 viewport
			DrawImage(render, splash, 0.0f, 0.0f, (float)width, (float)height);
		return;
	}

	scale = std::min(width / DialogWidth, height / DialogHeight);
	originX = std::round((width - DialogWidth * scale) * 0.5f);
	originY = std::round((height - DialogHeight * scale) * 0.5f);

	auto px = [&](float x) { return originX + x * scale; };
	auto py = [&](float y) { return originY + y * scale; };

	if (background)
		DrawImage(render, background.get(), px(0.0f), py(0.0f), background->Mip.Width * scale, background->Mip.Height * scale);

	// The original drew its text with an 8 point Windows font
	float buttonTextScale = buttonFont ? scale * 13.0f / std::max((float)buttonFont->GetGlyph('A').VSize, 1.0f) : scale;
	float textScale = textFont ? scale * 13.0f / std::max((float)textFont->GetGlyph('A').VSize, 1.0f) : scale;
	vec4 white(1.0f), gray(0.55f, 0.55f, 0.6f, 1.0f), light(0.85f, 0.9f, 1.0f, 1.0f);

	for (int i = 0; i < (int)widgets.size(); i++)
	{
		const Widget& widget = widgets[i];
		bool hot = widget.enabled && (widget.id == hoverId || widget.id == pressedId);
		float x = px(widget.x), y = py(widget.y), w = widget.w * scale, h = widget.h * scale;

		if (widget.type == Widget::Type::Button)
		{
			Image* image = !widget.enabled ? buttonDisabled.get() : hot ? buttonDown.get() : buttonUp.get();
			DrawImage(render, image, x, y, w, h);
			float lineHeight = buttonFont ? buttonFont->GetGlyph('A').VSize * buttonTextScale : 0.0f;
			DrawText(render, buttonFont, widget.text, x + w * 0.5f, y + (h - lineHeight) * 0.5f, buttonTextScale, widget.enabled ? white : gray, true);
		}
		else if (widget.type == Widget::Type::SlotButton)
		{
			int slotIndex = widget.id - ID_Slot1;
			// The frame bitmap is opaque, so the save's thumbnail goes on top of its inner area
			DrawImage(render, hot ? thumbDown.get() : thumbUp.get(), x, y, w, h);
			if (slotThumbs[slotIndex])
				DrawImage(render, slotThumbs[slotIndex].get(), x + w * 0.08f, y + h * 0.08f, w * 0.84f, h * 0.84f);
			// The slot text is part of the button ("Slot &1 - Empty"): draw it along the bottom of the frame
			float lineHeight = textFont ? textFont->GetGlyph('A').VSize * textScale : 0.0f;
			DrawText(render, textFont, widget.text, x + w * 0.5f, y + h - lineHeight - h * 0.1f, textScale, widget.enabled ? (hot ? white : light) : gray, true);
		}
		else if (widget.type == Widget::Type::Checkbox)
		{
			Image* box = *widget.checked ? checkOn.get() : checkOff.get();
			float boxSize = 12.0f * scale;
			DrawImage(render, box, x, y, boxSize, boxSize);
			DrawText(render, textFont, widget.text, x + boxSize + 6.0f * scale, y, textScale, hot ? white : light, false);
		}
		else if (widget.type == Widget::Type::Slider)
		{
			DrawText(render, textFont, widget.text, px(widget.x - DUX(6)), y - DUY(10) * scale, textScale, light, false);
			if (slider)
				DrawImage(render, slider.get(), x, y, w, slider->Mip.Height * scale);
			if (sliderKnob)
			{
				float knobWidth = sliderKnob->Mip.Width * scale;
				float knobX = x + (*widget.value / 255.0f) * (w - knobWidth);
				DrawImage(render, sliderKnob.get(), knobX, y + (slider ? (slider->Mip.Height - sliderKnob->Mip.Height) * 0.5f * scale : 0.0f), knobWidth, sliderKnob->Mip.Height * scale);
			}
			DrawText(render, textFont, "Low", x, y + DUY(16) * scale, textScale * 0.85f, gray, false);
			DrawText(render, textFont, "High", x + w - TextWidth(textFont, "High", textScale * 0.85f), y + DUY(16) * scale, textScale * 0.85f, gray, false);
		}
	}

	// Page title and instructions (Startup.int)
	const char* section = nullptr;
	switch (page)
	{
	case Page::Main: section = "IDDIALOG_FrontEndPageMainMenu"; break;
	case Page::NewGame: section = "IDDIALOG_FrontEndPageNewGame"; break;
	case Page::LoadGame: section = "IDDIALOG_FrontEndPageLoadGame"; break;
	case Page::Options: section = "IDDIALOG_FrontEndPageConfig"; break;
	case Page::Sound: section = "IDDIALOG_FrontEndPageConfigSound"; break;
	case Page::Video: section = "IDDIALOG_FrontEndPageConfigVideo"; break;
	default: break;
	}
	if (!section)
		return;

	if (page != Page::Main && page != Page::Options) // The title control is hidden on those two pages
	{
		std::string title = Text(section, "IDC_Title", "");
		DrawText(render, buttonFont, title, px(DialogWidth * 0.5f), py(DUY(page == Page::Sound ? 122 : page == Page::Video ? 124 : 108)), buttonTextScale, white, true);
	}

	// Word wrap the instructions into the 272x28 dialog unit box below the buttons
	std::string instructions = Text(section, "IDC_Instructions", "");
	float maxWidth = DUX(272) * scale;
	float lineY = py(DUY(301));
	std::string line, word;
	auto flush = [&]() {
		DrawText(render, textFont, line, px(DialogWidth * 0.5f), lineY, textScale, light, true);
		lineY += (textFont ? textFont->GetGlyph('A').VSize : 13) * textScale * 1.1f;
		line.clear();
	};
	for (size_t i = 0; i <= instructions.size(); i++)
	{
		char c = i < instructions.size() ? instructions[i] : ' ';
		if (c != ' ')
		{
			word.push_back(c);
			continue;
		}
		std::string candidate = line.empty() ? word : line + " " + word;
		if (!line.empty() && TextWidth(textFont, candidate, textScale) > maxWidth)
		{
			flush();
			line = word;
		}
		else
		{
			line = candidate;
		}
		word.clear();
	}
	if (!line.empty())
		flush();
}

void HP2FrontEnd::DrawLoadingScreen(RenderSubsystem* render, int width, int height)
{
	if (!loading)
		return;
	// 512x512 artwork shown while the first map loads
	float size = (float)std::min(width, height);
	DrawImage(render, loading.get(), (width - size) * 0.5f, (height - size) * 0.5f, size, size);
}

std::string HP2FrontEnd::Text(const char* section, const char* key, const char* fallback)
{
	std::string text = engine->packages->Localize("Startup", section, key);
	if (text.empty() || text.front() == '<') // Missing localization
		return fallback;
	return text;
}

std::unique_ptr<HP2FrontEnd::Image> HP2FrontEnd::LoadImage(const std::string& filename)
{
	fs::path path = rootFolder / "Help" / filename;
	if (!fs::exists(path))
		return nullptr;

	Array<uint8_t> file = File::read_all_bytes(path.string());
	if (file.size() < 54 || file[0] != 'B' || file[1] != 'M')
		return nullptr;

	auto u16 = [&](size_t offset) { return (uint32_t)file[offset] | ((uint32_t)file[offset + 1] << 8); };
	auto u32 = [&](size_t offset) { return u16(offset) | (u16(offset + 2) << 16); };

	uint32_t dataOffset = u32(10);
	uint32_t headerSize = u32(14);
	int width = (int32_t)u32(18);
	int height = (int32_t)u32(22);
	int bitsPerPixel = (int)u16(28);
	uint32_t compression = u32(30);
	uint32_t paletteCount = u32(46);
	if (compression != 0 || (bitsPerPixel != 8 && bitsPerPixel != 24 && bitsPerPixel != 32) || width <= 0 || height == 0)
		return nullptr;

	bool bottomUp = height > 0;
	height = std::abs(height);
	if (bitsPerPixel == 8 && paletteCount == 0)
		paletteCount = 256;
	size_t paletteOffset = 14 + (size_t)headerSize;
	size_t pitch = ((size_t)width * bitsPerPixel / 8 + 3) & ~(size_t)3;
	if (dataOffset + pitch * height > file.size() || paletteOffset + paletteCount * 4 > file.size())
		return nullptr;

	auto image = std::make_unique<Image>();
	image->Mip.Width = width;
	image->Mip.Height = height;
	image->Mip.Data.resize((size_t)width * height * 4);
	for (int y = 0; y < height; y++)
	{
		const uint8_t* src = file.data() + dataOffset + (bottomUp ? height - 1 - y : y) * pitch;
		uint8_t* dest = image->Mip.Data.data() + (size_t)y * width * 4;
		for (int x = 0; x < width; x++)
		{
			const uint8_t* bgr = bitsPerPixel == 8 ? file.data() + paletteOffset + std::min<uint32_t>(src[x], paletteCount - 1) * 4 : src + x * (bitsPerPixel / 8);
			dest[x * 4 + 0] = bgr[0];
			dest[x * 4 + 1] = bgr[1];
			dest[x * 4 + 2] = bgr[2];
			dest[x * 4 + 3] = 255;
		}
	}

	image->Info.CacheID = nextCacheID++;
	image->Info.Format = TextureFormat::BGRA8;
	image->Info.NumMips = 1;
	image->Info.Mips = &image->Mip;
	image->Info.USize = width;
	image->Info.VSize = height;
	return image;
}

void HP2FrontEnd::DrawImage(RenderSubsystem* render, Image* image, float x, float y, float w, float h)
{
	if (!image)
		return;
	image->Info.bRealtimeChanged = !image->Uploaded;
	image->Uploaded = true;
	render->DrawTile(image->Info, x, y, w, h, 0.0f, 0.0f, (float)image->Mip.Width, (float)image->Mip.Height, 1.0f, vec4(1.0f), vec4(0.0f), PF_TwoSided);
}

float HP2FrontEnd::TextWidth(UFont* font, const std::string& text, float textScale)
{
	if (!font)
		return 0.0f;
	float width = 0.0f;
	for (char c : text)
		width += font->GetGlyph(c).USize * textScale;
	return width;
}

void HP2FrontEnd::DrawText(RenderSubsystem* render, UFont* font, const std::string& text, float x, float y, float textScale, vec4 color, bool center)
{
	if (!font || text.empty())
		return;
	if (center)
		x -= std::round(TextWidth(font, text, textScale) * 0.5f);
	for (char c : text)
	{
		FontGlyph glyph = font->GetGlyph(c);
		if (glyph.Texture && glyph.USize > 0)
		{
			render->DrawTile(glyph.Texture, x, y, glyph.USize * textScale, glyph.VSize * textScale,
				(float)glyph.StartU, (float)glyph.StartV, (float)glyph.USize, (float)glyph.VSize, 1.0f, color, vec4(0.0f), PF_Masked | PF_TwoSided);
		}
		x += glyph.USize * textScale;
	}
}
