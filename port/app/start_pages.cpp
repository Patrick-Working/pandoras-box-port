// start_pages.cpp -- ISO2 (start_pages.h). Words on buttons begin with capitals, notes and questions are whole sentences (docs/UI_STANDARD.md D 10).
#include "start_pages.h"
#include "pb/text.h"

#include <algorithm>

namespace pbapp {
namespace pages {
namespace {

std::u16string FromUtf8(const std::string &s)
{
	std::u16string o;
	for (size_t i = 0; i < s.size();) {
		const unsigned char c = (unsigned char)s[i++];
		uint32_t v = c;
		int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
		if (more) v = c & (0x3f >> more);
		for (; more && i < s.size() && ((unsigned char)s[i] & 0xc0) == 0x80; more--) v = v << 6 | ((unsigned char)s[i++] & 0x3f);
		if (v > 0xffff) v = '?';
		o += (char16_t)v;
	}
	return o;
}

std::string Of(uint64_t have, uint64_t total) { return total ? std::to_string(have / 1000000) + " of " + Size(total) : Size(have) + " so far"; }

} // namespace

std::string Size(uint64_t bytes)
{
	if (bytes >= 10000000) return std::to_string((bytes + 500000) / 1000000) + " MB";
	const uint64_t t = (bytes + 50000) / 100000;
	return std::to_string(t / 10) + "." + std::to_string(t % 10) + " MB";
}

std::string Name(const std::string &utf8, size_t most)
{
	std::string s = pb::Utf16ToCp1252(FromUtf8(utf8));
	for (char &c : s) if ((unsigned char)c < 32) c = ' ';
	if (s.size() > most) s = s.substr(0, most - 13) + "\x85" + s.substr(s.size() - 12);
	return s;
}

View Welcome(const std::string &found)
{
	View v;
	v.title = "Welcome";
	v.text = {"This program needs the files of your own Pandora's Box disc. Choose an image of the disc (a file ending in .iso, .bin or .img). "
		"Its files are unpacked once."};
	if (!found.empty()) v.buttons.push_back({StartScreen::kFound, "Found: " + Name(found), false});
	v.buttons.push_back({StartScreen::kPick, "Pick a File", false});
	v.buttons.push_back({StartScreen::kAddress, "Paste a URL", false});
	v.buttons.push_back({StartScreen::kQuit, "Quit", false});
	v.normal = found.empty() ? StartScreen::kPick : StartScreen::kFound;
	v.back = StartScreen::kQuit;
	return v;
}

View Picking()
{
	View v;
	v.title = "Pick a File";
	v.text = {"Choose the image of your disc in the file window."};
	return v;
}

View Address(const std::string &address, size_t caret, bool all, bool typing, bool good, uint64_t have, uint64_t total)
{
	View v;
	v.title = "Paste a URL";
	v.field = true;
	v.address = address;
	v.caret = caret;
	v.all = all;
	v.typing = typing;
	v.text = {"If an image of your disc lies on a server, put its URL here.", "It begins with http:// or https://."};
	if (have) {
		v.text.push_back("An earlier download was not finished: " + Of(have, total) + " are here.");
		v.buttons.push_back({StartScreen::kContinue, "Continue", false});
	}
	v.buttons.push_back({StartScreen::kFetch, "Download", !good});
	v.buttons.push_back({StartScreen::kBack, "Back", false});
	v.row = true;
	v.normal = StartScreen::kFetch;
	v.back = StartScreen::kBack;
	return v;
}

View Downloading(uint64_t have, uint64_t total, double perSecond, bool again)
{
	View v;
	v.title = "Downloading";
	v.text = {again ? "The connection was lost. Trying again." : "The disc image comes into this program's own folder."};
	v.bar = true;
	v.part = total ? (double)have / (double)total : -1;
	v.under = Of(have, total);
	if (!again && total > have && perSecond > 1000) {
		const double left = (double)(total - have) / perSecond;
		if (left < 60) v.under += ", less than a minute left";
		else if (left < 5400) { const int m = (int)(left / 60 + .5); v.under += ", about " + std::to_string(m) + (m == 1 ? " minute left" : " minutes left"); }
		else v.under += ", more than an hour left";
	}
	v.buttons = {{StartScreen::kCancel, "Cancel", false}};
	v.row = true;
	v.back = StartScreen::kCancel;
	return v;
}

View Working(Work what, uint64_t done, uint64_t total)
{
	View v;
	v.bar = true;
	v.row = true;
	v.part = total ? (double)done / (double)total : -1;
	if (what == Work::Looking) {
		v.title = "One Moment";
		v.text = {"Looking for an image of the disc."};
	} else if (what == Work::Checking) {
		v.title = "One Moment";
		v.text = {"Checking the disc image."};
	} else if (what == Work::PackUnpacking || what == Work::PackOpening) {
		v.title = what == Work::PackUnpacking ? "Unpacking" : "Checking the Pictures";
		v.text = {what == Work::PackUnpacking ? "The pictures are unpacked from the HD pack." : "Every picture is opened once before the game uses it."};
		if (total) v.under = Of(done, total);
	} else {
		v.title = what == Work::Unpacking ? "Unpacking" : "Checking the Files";
		v.text = {what == Work::Unpacking ? "The game's files are unpacked from the disc image. This is done only once." : "What was unpacked is read once more and compared with the disc image."};
		if (total) v.under = Of(done, total);
	}
	v.buttons = {{StartScreen::kCancel, "Cancel", false}};
	v.back = StartScreen::kCancel;
	return v;
}

View Trouble(const std::string &why, bool again)
{
	View v;
	v.title = "That Did Not Work";
	v.text = {why};
	v.row = true;
	if (again) v.buttons.push_back({StartScreen::kAgain, "Try Again", false});
	v.buttons.push_back({StartScreen::kOk, again ? "Back" : "OK", false});
	v.normal = again ? StartScreen::kAgain : StartScreen::kOk;
	v.back = StartScreen::kOk;
	return v;
}

View Question(const std::string &file, uint64_t bytes)
{
	View v;
	v.title = "The Game Is Ready";
	v.text = {"Delete the disc image to free " + Size(bytes) + "?", Name(file, 48), "The game does not need it any more. Without it, a new installation needs your disc again."};
	v.buttons = {{StartScreen::kKeep, "Keep", false}, {StartScreen::kDelete, "Delete", false}};
	v.row = true;
	v.normal = v.back = StartScreen::kKeep;
	v.marked = true;
	return v;
}

View NotDeleted(const std::string &why)
{
	View v;
	v.title = "The Game Is Ready";
	v.text = {"The disc image was not deleted: " + why + "."};
	v.buttons = {{StartScreen::kOk, "OK", false}};
	v.row = true;
	v.normal = v.back = StartScreen::kOk;
	return v;
}

View Pack(const std::string &found)
{
	View v;
	v.title = "Load HD Pack";
	v.text = {"An HD pack is one file (.zip) with sharper pictures for the game. Choose the file, or put in the URL it can be downloaded from."};
	if (!found.empty()) v.buttons.push_back({StartScreen::kFound, "Found: " + Name(found), false});
	v.buttons.push_back({StartScreen::kPick, "Pick a File", false});
	v.buttons.push_back({StartScreen::kAddress, "Paste a URL", false});
	v.buttons.push_back({StartScreen::kBack, "Back", false});
	v.normal = found.empty() ? StartScreen::kPick : StartScreen::kFound;
	v.back = StartScreen::kBack;
	return v;
}

View ForPack(View v)
{
	static const char *const words[][2] = {
		{"Choose the image of your disc in the file window.", "Choose the HD pack in the file window."},
		{"If an image of your disc lies on a server, put its URL here.", "If your HD pack lies on a server, put its URL here."},
		{"The disc image comes into this program's own folder.", "The HD pack comes into this program's own folder."},
		{"Looking for an image of the disc.", "Looking for an HD pack that was downloaded earlier."},
		{"Checking the disc image.", "Checking the HD pack."},
		{"The Game Is Ready", "The HD Pack Is Loaded"},
		{"The game does not need it any more. Without it, a new installation needs your disc again.", "The game does not need it any more: its pictures are unpacked."}};
	auto turn = [&](std::string &s) {
		for (const auto &w : words) if (s == w[0]) s = w[1];
		for (const char *head : {"Delete the disc image", "The disc image was not deleted"}) {
			const std::string h = head;
			if (s.compare(0, h.size(), h) == 0) s.replace(s.find("disc image"), 10, h[0] == 'D' ? "pack" : "HD pack");
		}
	};
	turn(v.title);
	for (std::string &t : v.text) turn(t);
	return v;
}

View PackLoaded()
{
	View v;
	v.title = "The HD Pack Is Loaded";
	v.text = {"The game shows its pictures now."};
	v.buttons = {{StartScreen::kOk, "OK", false}};
	v.row = true;
	v.normal = v.back = StartScreen::kOk;
	return v;
}

} // namespace pages
} // namespace pbapp
