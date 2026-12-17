#include "SessionManager.hpp"
#include <fcntl.h>
#include <sstream>
#include <unistd.h>

static const std::time_t SESSION_LIFETIME = 1800;
static const size_t MAX_SESSIONS = 4096;
static const char COOKIE_NAME[] = "webserv_sid";

std::string SessionManager::randomToken()
{
	unsigned char bytes[32];
	const char *hex = "0123456789abcdef";
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd < 0)
		return "";

	size_t received = 0;
	while (received < sizeof(bytes))
	{
		ssize_t n = read(fd, bytes + received, sizeof(bytes) - received);
		if (n <= 0)
		{
			close(fd);
			return "";
		}
		received += static_cast<size_t>(n);
	}
	close(fd);

	std::string token;
	token.reserve(sizeof(bytes) * 2);
	for (size_t i = 0; i < sizeof(bytes); ++i)
	{
		token += hex[bytes[i] >> 4];
		token += hex[bytes[i] & 15];
	}
	return token;
}

std::string SessionManager::readCookie(const HTTPMessage &request)
{
	std::map<std::string, std::string>::const_iterator header = request.headers.find("cookie");
	if (header == request.headers.end())
		return "";

	const std::string &cookies = header->second;
	std::string id;
	bool found = false;
	size_t pos = 0;
	while (pos < cookies.size())
	{
		size_t end = cookies.find(';', pos);
		if (end == std::string::npos)
			end = cookies.size();
		std::string part = cookies.substr(pos, end - pos);
		size_t start = part.find_first_not_of(" \t");
		if (start != std::string::npos)
			part.erase(0, start);
		size_t eq = part.find('=');
		if (eq != std::string::npos && part.substr(0, eq) == COOKIE_NAME)
		{
			if (found)
				return ""; // Reject duplicate session cookies.
			found = true;
			id = part.substr(eq + 1);
		}
		pos = end + 1;
	}
	if (!found || id.size() != 64)
		return "";
	for (size_t i = 0; i < id.size(); ++i)
	{
		if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f')))
			return "";
	}
	return id;
}

std::string SessionManager::formValue(const std::string &body, const std::string &name)
{
	std::string result;
	bool found = false;
	size_t pos = 0;
	while (pos < body.size())
	{
		size_t end = body.find('&', pos);
		if (end == std::string::npos)
			end = body.size();
		size_t eq = body.find('=', pos);
		if (eq != std::string::npos && eq < end && body.substr(pos, eq - pos) == name)
		{
			if (found)
				return ""; // Duplicate fields are invalid.
			found = true;
			result = body.substr(eq + 1, end - eq - 1);
		}
		pos = end + 1;
	}
	return result;
}

bool SessionManager::secureEqual(const std::string &a, const std::string &b)
{
	if (a.size() != b.size())
		return false;
	unsigned char diff = 0;
	for (size_t i = 0; i < a.size(); ++i)
		diff |= static_cast<unsigned char>(a[i] ^ b[i]);
	return diff == 0;
}

std::string SessionManager::cookieHeader(const std::string &id, bool expire)
{
	return std::string(COOKIE_NAME) + "=" + id +
		   "; Path=/session; Max-Age=" + (expire ? "0" : "1800") + "; HttpOnly; SameSite=Lax";
}

std::string SessionManager::renderPage(const Session &session)
{
	std::ostringstream html;
	html << "<!DOCTYPE html><html lang=\"en\"><head>"
			"<meta charset=\"utf-8\"><title>Webserv Session Bonus</title>"
			"</head><body><h1>C++ Session Bonus</h1>"
			"<p>Visit count: "
		 << session.visits
		 << "</p>"
			"<form method=\"POST\" action=\"/session\">"
			"<input type=\"hidden\" name=\"csrf\" value=\""
		 << session.csrf
		 << "\">"
			"<button type=\"submit\" name=\"action\" value=\"increment\">"
			"Add one visit</button> "
			"<button type=\"submit\" name=\"action\" value=\"logout\">"
			"Log out</button></form></body></html>";
	return html.str();
}

void SessionManager::removeExpired(std::time_t now)
{
	std::map<std::string, Session>::iterator it = sessions_.begin();
	while (it != sessions_.end())
	{
		if (it->second.expires <= now)
			sessions_.erase(it++);
		else
			++it;
	}
}

int SessionManager::handle(const HTTPMessage &request, HTTPResponse &response)
{
	response.content_type = "text/html; charset=utf-8";
	response.headers["Cache-Control"] = "no-store";
	response.headers["X-Content-Type-Options"] = "nosniff";
	const std::time_t now = std::time(NULL);
	removeExpired(now);
	const std::string id = readCookie(request);
	if (request.method == "GET")
		return handleGet(id, now, response);
	return handlePost(request, id, now, response);
}

int SessionManager::handleGet(const std::string &id, std::time_t now, HTTPResponse &response)
{
	std::map<std::string, Session>::iterator it = sessions_.find(id);
	std::string current_id = id;
	if (it == sessions_.end())
	{
		if (sessions_.size() >= MAX_SESSIONS)
			return 503;
		current_id = randomToken();
		std::string csrf = randomToken();
		if (current_id.empty() || csrf.empty() || sessions_.find(current_id) != sessions_.end())
			return 500;
		Session session;
		session.visits = 0;
		session.expires = now + SESSION_LIFETIME;
		session.csrf = csrf;
		it = sessions_.insert(std::make_pair(current_id, session)).first;
	}
	it->second.expires = now + SESSION_LIFETIME;
	response.headers["Set-Cookie"] = cookieHeader(current_id, false);
	response.body = renderPage(it->second);
	return 200;
}

int SessionManager::handlePost(const HTTPMessage &request, const std::string &id, std::time_t now,
							   HTTPResponse &response)
{
	std::map<std::string, Session>::iterator it = sessions_.find(id);

	if (request.method != "POST")
		return 405;
	if (it == sessions_.end())
		return 403;
	if (request.body.size() > 1024)
		return 400;

	std::map<std::string, std::string>::const_iterator type = request.headers.find("content-type");
	const std::string media = "application/x-www-form-urlencoded";
	if (type == request.headers.end() || type->second.compare(0, media.size(), media) != 0 ||
		(type->second.size() > media.size() && type->second[media.size()] != ';'))
		return 400;

	const std::string action = formValue(request.body, "action");
	const std::string csrf = formValue(request.body, "csrf");
	if (!secureEqual(csrf, it->second.csrf))
		return 403;

	if (action == "logout")
	{
		sessions_.erase(it);
		response.headers["Set-Cookie"] = cookieHeader("", true);
	}
	else if (action == "increment")
	{
		if (it->second.visits < 1000000000UL)
			++it->second.visits;
		it->second.expires = now + SESSION_LIFETIME;
		response.headers["Set-Cookie"] = cookieHeader(id, false);
	}
	else
		return 400;

	response.headers["Location"] = "/session";
	return 303;
}
