#ifndef SESSION_BONUS_HPP
# define SESSION_BONUS_HPP

#include "Socket.hpp"
#include <ctime>
#include <map>
#include <string>

class SessionManager
{
	private:
		struct Session
		{
			size_t visits;
			std::time_t expires;
			std::string csrf;
		};
		std::map<std::string, Session> sessions_;

		static std::string	randomToken();
		static std::string	readCookie(const HTTPMessage& request);
		static std::string	formValue(const std::string& body, const std::string& name);
		static bool			secureEqual(const std::string& a, const std::string& b);
		static std::string	cookieHeader(const std::string& id, bool expire);
		static std::string	renderPage(const Session& session);

		int	handleGet(const std::string& id, std::time_t now, HTTPResponse& response);
		int	handlePost(const HTTPMessage& request, const std::string& id, std::time_t now,
					HTTPResponse& response);
		void	removeExpired(std::time_t now);

	public:
		int	handle(const HTTPMessage& request, HTTPResponse& response);
};

#endif
