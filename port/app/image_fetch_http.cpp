// image_fetch_http.cpp -- ISO2 (image_fetch.h): one request with what the system has. Windows: WinHTTP, asynchronous, so that Cancel never waits for a
// server that says nothing. Android: android_calls.cpp. Elsewhere: none yet, and the window does not offer the address.
#include "image_fetch.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <vector>

namespace pbapp {
namespace {

struct Call {                                    // what WinHTTP's own threads write into
	HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr), gone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	std::atomic<bool> failed{false};
	std::atomic<DWORD> error{0}, amount{0};
	~Call() { CloseHandle(event); CloseHandle(gone); }
};

void CALLBACK Told(HINTERNET, DWORD_PTR context, DWORD what, void *info, DWORD length)
{
	Call *c = (Call *)context;
	if (!c) return;
	switch (what) {
	case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
		c->error = ((WINHTTP_ASYNC_RESULT *)info)->dwError;
		c->failed = true;
		SetEvent(c->event);
		break;
	case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: c->amount = length; SetEvent(c->event); break;
	case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
	case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: SetEvent(c->event); break;
	case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: SetEvent(c->gone); break;
	}
}

std::wstring Wide(const std::string &s) { return std::wstring(s.begin(), s.end()); }   // (ASCII: CleanAddress)

std::string Header(HINTERNET r, DWORD which)
{
	wchar_t b[512];
	DWORD n = sizeof b;
	if (!WinHttpQueryHeaders(r, which, WINHTTP_HEADER_NAME_BY_INDEX, b, &n, WINHTTP_NO_HEADER_INDEX)) return "";
	std::string s;
	for (DWORD i = 0; i < n / 2; i++) s += b[i] < 128 ? (char)b[i] : '?';
	return s;
}

std::string Reason(DWORD e)
{
	switch (e) {
	case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "no server with this name was found, or there is no connection to the internet";
	case ERROR_WINHTTP_CANNOT_CONNECT: return "the server does not answer";
	case ERROR_WINHTTP_TIMEOUT: return "the server took too long to answer";
	case ERROR_WINHTTP_SECURE_FAILURE: return "the server could not prove who it is (its certificate is not valid)";
	case ERROR_WINHTTP_REDIRECT_FAILED: return "the server sends the program round in circles";
	case ERROR_WINHTTP_INVALID_URL:
	case ERROR_WINHTTP_UNRECOGNIZED_SCHEME: return "the URL is not valid";
	default: return "the connection was lost";
	}
}

} // namespace

bool CanFetch() { return true; }

Http HttpGet(const std::string &url, uint64_t from, const std::string &same, const HttpCalls &c, std::string *why)
{
	const std::wstring u = Wide(url);
	URL_COMPONENTS p{};
	p.dwStructSize = sizeof p;
	p.dwHostNameLength = p.dwUrlPathLength = p.dwExtraInfoLength = (DWORD)-1;
	auto broken = [&](DWORD e) { if (why) *why = Reason(e); return Http::Broken; };
	if (!WinHttpCrackUrl(u.c_str(), 0, 0, &p)) return broken(GetLastError());
	const std::wstring host(p.lpszHostName, p.dwHostNameLength);
	std::wstring path = p.dwUrlPathLength + p.dwExtraInfoLength ? std::wstring(p.lpszUrlPath) : L"/";
	if (path[0] != L'/') path = L"/" + path;

	HINTERNET session = WinHttpOpen(L"pb_game", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, WINHTTP_FLAG_ASYNC);
	if (!session) session = WinHttpOpen(L"pb_game", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, WINHTTP_FLAG_ASYNC);   // (before Windows 8.1)
	HINTERNET server = session ? WinHttpConnect(session, host.c_str(), p.nPort, 0) : nullptr;
	HINTERNET request = server ? WinHttpOpenRequest(server, L"GET", path.c_str(), nullptr, nullptr, nullptr, p.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
	Call call;
	DWORD_PTR self = (DWORD_PTR)&call;
	auto close = [&] {
		if (request) {
			WinHttpCloseHandle(request);
			WaitForSingleObject(call.gone, INFINITE);           // (after this none of WinHTTP's threads knows `call` or `buffer` any more)
		}
		if (server) WinHttpCloseHandle(server);
		if (session) WinHttpCloseHandle(session);
	};
	std::vector<uint8_t> buffer(32 << 10);                       // (WinHTTP waits until it is full: small, so that a slow line shows its progress)
	if (request && (!WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &self, sizeof self) ||
		WinHttpSetStatusCallback(request, Told, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) == WINHTTP_INVALID_STATUS_CALLBACK)) {
		WinHttpCloseHandle(request);                            // (no callback is set: none will come)
		request = nullptr;
	}
	if (!request) {
		const DWORD e = GetLastError();
		close();
		return broken(e);
	}
	WinHttpSetTimeouts(request, 15000, 15000, 15000, 30000);
	DWORD no = WINHTTP_DISABLE_COOKIES;
	WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &no, sizeof no);

	bool stopped = false;
	auto wait = [&](BOOL begun) {                               // true: the step is done
		if (!begun) { call.error = GetLastError(); call.failed = true; return false; }
		while (WaitForSingleObject(call.event, 50) == WAIT_TIMEOUT)
			if (c.stop()) { stopped = true; return false; }
		if (c.stop()) stopped = true;
		return !stopped && !call.failed;
	};
	std::wstring more = L"Accept: */*\r\nAccept-Encoding: identity\r\n";
	if (from) more += L"Range: bytes=" + std::to_wstring(from) + L"-\r\nIf-Range: " + Wide(same) + L"\r\n";
	auto done = [&](Http r) {
		const DWORD e = call.error;
		close();
		if (stopped) return Http::Stopped;
		return r == Http::Broken ? broken(e) : r;
	};
	if (!wait(WinHttpSendRequest(request, more.c_str(), (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, self))) return done(Http::Broken);
	if (!wait(WinHttpReceiveResponse(request, nullptr))) return done(Http::Broken);
	HttpHead h;
	h.status = std::atoi(Header(request, WINHTTP_QUERY_STATUS_CODE).c_str());
	const std::string length = Header(request, WINHTTP_QUERY_CONTENT_LENGTH);
	if (!length.empty()) h.length = _strtoi64(length.c_str(), nullptr, 10);
	h.type = Header(request, WINHTTP_QUERY_CONTENT_TYPE);
	h.tag = Header(request, WINHTTP_QUERY_ETAG);
	h.date = Header(request, WINHTTP_QUERY_LAST_MODIFIED);
	h.range = Header(request, WINHTTP_QUERY_CONTENT_RANGE);
	if (!c.head(h)) return done(Http::Whole);
	for (;;) {
		if (!wait(WinHttpReadData(request, buffer.data(), (DWORD)buffer.size(), nullptr))) return done(Http::Broken);
		const DWORD k = call.amount;
		if (!k || !c.take(buffer.data(), k)) return done(Http::Whole);
	}
}

} // namespace pbapp

#elif !defined(__ANDROID__)

namespace pbapp {
bool CanFetch() { return false; }
Http HttpGet(const std::string &, uint64_t, const std::string &, const HttpCalls &, std::string *why)
{
	if (why) *why = "this system has no way to download yet";
	return Http::Broken;
}
} // namespace pbapp

#endif
