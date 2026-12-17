#include "Socket.hpp"

std::string Socket::find_type(std::string root_path)
{
	std::string type;
	std::map<std::string, std::string> mime_types;
	mime_types.insert(std::make_pair("html", "text/html"));
	mime_types.insert(std::make_pair("htm", "text/html"));
	mime_types.insert(std::make_pair("css", "text/css"));
	mime_types.insert(std::make_pair("js", "text/javascript"));
	mime_types.insert(std::make_pair("mjs", "text/javascript"));
	mime_types.insert(std::make_pair("txt", "text/plain"));
	mime_types.insert(std::make_pair("pdf", "application/pdf"));
	mime_types.insert(std::make_pair("png", "image/png"));
	mime_types.insert(std::make_pair("jpg", "image/jpeg"));
	mime_types.insert(std::make_pair("jpeg", "image/jpeg"));
	mime_types.insert(std::make_pair("gif", "image/gif"));
	mime_types.insert(std::make_pair("mp3", "audio/mpeg"));
	mime_types.insert(std::make_pair("mp4", "video/mp4"));
	mime_types.insert(std::make_pair("zip", "application/zip"));
	mime_types.insert(std::make_pair("c", "text/x-c"));

	size_t extension_pos = root_path.rfind(".");
	size_t slash_pos = root_path.find_last_of("/\\");
	if (extension_pos == std::string::npos || extension_pos < slash_pos + 1)
	{
		return "application/octet-stream";
	}
	std::string extension = root_path.substr(extension_pos + 1);

	for (size_t i = 0; i < extension.size(); i++)
	{
		extension[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(extension[i])));
	}

	std::map<std::string, std::string>::iterator it = mime_types.find(extension);
	if (it != mime_types.end())

		return it->second;

	return "application/octet-stream";
}

std::string Socket::get_status_msg(int status)
{
	switch (status)
	{
	case 200:
		return "OK";
	case 201:
		return "Created";
	case 204:
		return "No Content";
	case 301:
		return "Moved Permanently";
	case 302:
		return "Found";
	case 303:
		return "See Other";
	case 307:
		return "Temporary Redirect";
	case 308:
		return "Permanent Redirect";
	case 400:
		return "Bad Request";
	case 403:
		return "Forbidden";
	case 404:
		return "Not Found";
	case 405:
		return "Method Not Allowed";
	case 408:
		return "Request Timeout";
	case 409:
		return "Conflict";
	case 413:
		return "Payload Too Large";
	case 500:
		return "Internal Server Error";
	case 501:
		return "Not Implemented";
	case 502:
		return "Bad Gateway";
	case 503:
		return "Service Unavailable";
	case 504:
		return "Gateway Timeout";
	case 505:
		return "HTTP Version Not Supported";
	default:
		return "Error";
	}
}

std::string Socket::get_error_body(int status)
{
	switch (status)
	{
	case 400:
		return "Bad Request body";
	case 403:
		return "Forbidden body";
	case 404:
		return "Not Found body";
	case 405:
		return "Method Not Allowed body";
	case 408:
		return "Request Timeout";
	case 409:
		return "Conflict";
	case 413:
		return "Payload Too Large body";
	case 500:
		return "Internal Server Error body";
	case 501:
		return "Not Implemented body";
	case 502:
		return "Bad Gateway";
	case 504:
		return "Gateway Timeout";
	case 505:
		return "HTTP Version Not Supported body";
	default:
		return "Error";
	}
}

bool Socket::load_error_file(HTTPResponse &response, serverCfg &server)
{
	for (size_t i = 0; i < server.error_pages.size(); i++)
	{
		if (server.error_pages[i].first != response.status)
			continue;

		std::string error_path = server.root;
		if (!error_path.empty() && error_path[error_path.size() - 1] != '/')
		{
			if (server.error_pages[i].second[0] != '/')
				error_path += "/";
		}
		error_path += server.error_pages[i].second;
		std::ifstream errorFile(error_path.c_str());
		if (!errorFile.is_open())
			return false;

		std::string file_contents((std::istreambuf_iterator<char>(errorFile)),
								  std::istreambuf_iterator<char>());
		response.body = file_contents;
		response.content_type = find_type(error_path);
		return true;
	}
	return false;
}

std::string Socket::build_response(HTTPResponse &response, serverCfg &server)
{
	std::string msg;

	msg = get_status_msg(response.status);
	if (response.status == 204)
	{
		return "HTTP/1.1 204 No Content\r\n"
			   "Connection: close\r\n"
			   "\r\n";
	}
	if (response.status >= 400 && response.body.empty())
	{
		if (!load_error_file(response, server))
		{
			response.body = get_error_body(response.status);
			response.content_type = "text/plain";
		}
	}

	std::stringstream stat;
	stat << response.status;

	std::stringstream len;
	len << response.body.size();

	std::string headers = "HTTP/1.1 " + stat.str() + " " + msg +
						  "\r\n"
						  "Content-Length: " +
						  len.str() + "\r\n";

	if (!response.content_type.empty())
		headers += "Content-Type: " + response.content_type + "\r\n";

	for (std::map<std::string, std::string>::const_iterator it = response.headers.begin();
		 it != response.headers.end(); ++it)
	{
		headers += it->first + ": " + it->second + "\r\n";
	}
	for (size_t i = 0; i < response.extra_headers.size(); ++i)
	{
		headers +=
			response.extra_headers[i].first + ": " + response.extra_headers[i].second + "\r\n";
	}
	headers += "Connection: close\r\n";
	headers += "\r\n";

	return headers + response.body;
}
