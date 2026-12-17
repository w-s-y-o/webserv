#include "Router.hpp"
#include <fcntl.h>
#include <cstdio>
#include <cerrno>

// How it works:
// 1. The target URL is matched against the location paths in the server configuration.
// 2. The longest matching location is selected. (If no location matches, the default location "/" is used.)
const locationCfg *Router::find_location(const serverCfg &server, const std::string &target)
{

	const locationCfg *best_loc = NULL;

	for (size_t i = 0; i < server.locations.size(); i++)
	{
		const std::string &prefix = server.locations[i].path;

		if (target.compare(0, prefix.size(), prefix) != 0)
			continue;
		if (prefix != "/" && target.size() > prefix.size() && target[prefix.size()] != '/')
			continue;
		if (best_loc == NULL || prefix.size() > best_loc->path.size())
			best_loc = &server.locations[i];
	}
	return best_loc;
}

int Router::convert_hex(char c)
{
	if (c >= '0' && c <= '9')
		return (c - '0');
	else if (c >= 'A' && c <= 'F')
		return (c - 'A' + 10);
	else if (c >= 'a' && c <= 'f')
		return (c - 'a' + 10);
	return (-1);
}

// Returns 200 on success, or an HTTP error code on failure.
// The path is extracted from the target URL and decoded.
// If the target is invalid, an error code is returned.
int Router::get_url_path(const std::string &target, std::string &path)
{
	std::string raw;
	unsigned char c;
	int high;
	int low;
	size_t start = 1;
	size_t end;

	if (target.empty() || target[0] != '/')
		return (400);
	raw = target.substr(0, target.find('?'));
	path.clear();

	// Decode the URL and check for invalid characters.
	for (size_t i = 0; i < raw.size(); i++)
	{
		c = raw[i];
		if (c == '%')
		{
			if (i + 2 >= raw.size())
				return (400);
			high = convert_hex(raw[i + 1]);
			low = convert_hex(raw[i + 2]);
			if (high < 0 || low < 0)
				return (400);
			c = static_cast<unsigned char>(high * 16 + low);
			i += 2;
		}
		if (c < 32 || c == 127 || c == '\\' || c == '?' || c == '#')
			return (400);
		path += static_cast<char>(c);
	}

	// Check for ".." in the path to prevent directory traversal attacks.
	while (start < path.size())
	{
		end = path.find('/', start);
		if (path.substr(start, end == std::string::npos ? end : end - start) == "..")
			return (403);
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	return (200);
}

std::string Router::escape_html(const std::string &value)
{
	std::string result;

	for (size_t i = 0; i < value.size(); ++i)
	{
		unsigned char c = static_cast<unsigned char>(value[i]);

		if (c == '&')
			result += "&amp;";
		else if (c == '<')
			result += "&lt;";
		else if (c == '>')
			result += "&gt;";
		else if (c == '"')
			result += "&quot;";
		else if (c == '\'')
			result += "&#39;";
		else if (c < 32 || c == 127)
			result += '?';
		else
			result += value[i];
	}
	return (result);
}

std::string Router::encode_url(const std::string &value, bool keep_slash)
{
	const char *hex = "0123456789ABCDEF";
	std::string result;

	for (size_t i = 0; i < value.size(); ++i)
	{
		unsigned char c = static_cast<unsigned char>(value[i]);

		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '_' || c == '.' || c == '~' || (keep_slash && c == '/'))
		{
			result += static_cast<char>(c);
		}
		else
		{
			result += '%';
			result += hex[c >> 4];
			result += hex[c & 15];
		}
	}
	return result;
}

int Router::serve_directory_listing(const std::string &directory, const std::string &url,
									HTTPResponse &response)
{
	DIR *dir = opendir(directory.c_str());

	if (dir == NULL)
		return 403;

	std::string base = url;

	if (base.empty() || base[base.size() - 1] != '/')
		base += '/';

	std::string html = "<!DOCTYPE html><html><head><meta charset=\"UTF-8\">"
					   "<title>Directory listing</title></head><body>"
					   "<h1>Directory listing</h1><ul>";

	struct dirent *entry;

	while ((entry = readdir(dir)) != NULL)
	{
		std::string name = entry->d_name;

		if (name == "." || name == "..")
			continue;

		html += "<li><a href=\"" + encode_url(base, true) + encode_url(name, false) + "\">" +
				escape_html(name) + "</a></li>";
	}

	closedir(dir);

	html += "</ul></body></html>";

	response.body = html;
	response.content_type = "text/html; charset=utf-8";

	return 200;
}

bool Router::has_symlink(const std::string &root, const std::string &rel)
{
	std::string cur = root;
	size_t pos = 0;

	while (pos < rel.size())
	{
		size_t next = rel.find('/', pos);
		if (next == std::string::npos)
			next = rel.size();
		if (next > pos)
		{
			cur += "/" + rel.substr(pos, next - pos);
			int fd = open(cur.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
			if (fd == -1 && errno == ELOOP)
				return true;
			if (fd != -1)
				close(fd);
		}
		pos = next + 1;
	}
	return false;
}

// Returns 200 on success, or an HTTP error code on failure.
// The file is read and the response body and content type are set.
int Router::serve_static_file(const serverCfg &server, const locationCfg &location,
							  const std::string &path, HTTPResponse &response,
							  const std::string &target)
{
	bool custom_root = !location.root.empty();
	std::string file_path = custom_root ? location.root : server.root;
	std::string suffix;
	struct stat info;

	if (file_path.empty())
		return (500);

	// If the location has a custom root, remove the location path from the target URL to get the relative path.
	// Custom root example:
	// location.path = "/images"
	// location.root = "/var/www/images"
	// target = "/images/picture.jpg"
	suffix = custom_root && location.path != "/" ? path.substr(location.path.size()) : path;

	// Remove trailing slash from file_path if suffix starts with a slash to avoid double slashes.
	// suffix example:
	// suffix = "/picture.jpg"
	if (file_path[file_path.size() - 1] == '/' && !suffix.empty() && suffix[0] == '/')
		file_path.erase(file_path.size() - 1);
	
	// Combine the root and suffix to get the full file path.
	std::string root_dir = file_path;
	file_path += suffix;

	// Check for symlinks in the path to prevent directory traversal attacks.
	// symlink example:
	// symlink = "/var/www/images/../secret.txt"	
	if (has_symlink(root_dir, suffix))
		return (403);
	if (stat(file_path.c_str(), &info) != 0)
		return (404);
	
	// If the path is a directory, resolve it to either an index file or a directory listing.
	if (S_ISDIR(info.st_mode))
	{
		int result = resolve_directory(location, root_dir, file_path, path, response, target);
		if (result != 0)
			return result;
		if (stat(file_path.c_str(), &info) != 0)
			return 404;
	}
	// If the path is not a regular file, return 403 Forbidden.
	if (!S_ISREG(info.st_mode))
		return (403);
	return read_static_file(file_path, response);
}

// Returns true if the method is allowed for the location, false otherwise.
bool Router::is_method_allowed(const locationCfg &location, const std::string &method)
{
	for (size_t i = 0; i < location.methods.size(); i++)
	{
		if (location.methods[i] == method)
		{
			return true;
		}
	}
	return false;
}

bool Router::upload_file_path(const locationCfg &location, const std::string &url,
							  std::string &result)
{
	size_t start;
	std::string name;

	if (!location.upload || location.upload_store.empty())
		return (false);
	start = location.path == "/" ? 1 : location.path.size() + 1;
	if (url.size() <= start)
		return (false);
	name = url.substr(start);
	if (name.empty() || name[0] == '.' || name == "..")
		return (false);
	if (name.find('/') != std::string::npos ||
		name.find('\\') != std::string::npos)
		return (false);
	for (size_t i = 0; i < name.size(); ++i)
	{
		unsigned char c = static_cast<unsigned char>(name[i]);

		if (c < 32 || c == 127)
			return (false);
	}
	result = location.upload_store;
	if (result[result.size() - 1] != '/')
		result += '/';
	result += name;
	return (true);
}

bool Router::valid_upload_directory(const std::string &dir)
{
	int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);

	if (fd == -1)
		return (false);
	close(fd);
	return (true);
}

int Router::save_upload_file(const locationCfg &location, const std::string &url,
							 const std::string &body)
{
	std::string filename;
	int fd;
	size_t sent = 0;

	if (!upload_file_path(location, url, filename))
		return (403);
	if (!valid_upload_directory(location.upload_store))
		return (403);
	
	// Open the file for writing. If the file already exists, return 409 Conflict.
	fd = open(filename.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
	if (fd == -1)
	{
		struct stat info;
		return stat(filename.c_str(), &info) == 0 ? 409 : 403;
	}
	// Write the body to the file in chunks of 4096 bytes.
	// If any write fails, close the file and delete it.
	while (sent < body.size())
	{
		size_t count = body.size() - sent;
		ssize_t n;

		// Limit the write size to 4096 bytes to avoid large writes.
		if (count > 4096)
			count = 4096;
		n = write(fd, body.data() + sent, count);
		if (n <= 0)
		{
			close(fd);
			std::remove(filename.c_str());
			return (500);
		}
		sent += static_cast<size_t>(n);
	}
	if (close(fd) == -1)
	{
		std::remove(filename.c_str());
		return (500);
	}
	return (201);
}

int Router::delete_upload_file(const locationCfg &location, const std::string &url)
{
	std::string filename;
	struct stat info;

	if (!upload_file_path(location, url, filename))
		return (403);
	if (!valid_upload_directory(location.upload_store))
		return (403);
	if (stat(filename.c_str(), &info) != 0)
		return (404);
	if (!S_ISREG(info.st_mode))
		return (403);
	if (std::remove(filename.c_str()) != 0)
		return (403);
	return (204);
}

int Router::resolve_directory(const locationCfg &location, const std::string &root_dir,
							  std::string &file_path, const std::string &path,
							  HTTPResponse &response, const std::string &target)
{
	std::string directory = file_path;
	std::string index_path = directory;
	if (index_path[index_path.size() - 1] != '/')
		index_path += '/';
	index_path += location.index.empty() ? "index.html" : location.index;

	// Check for symlinks in the path to prevent directory traversal attacks.
	if (has_symlink(root_dir, index_path.substr(root_dir.size())))
		return (403);

	struct stat index_info;
	bool has_index = stat(index_path.c_str(), &index_info) == 0 && S_ISREG(index_info.st_mode);

	if (!has_index && !location.directory_listing)
		return (404);

	if (path.empty() || path[path.size() - 1] != '/')
	{
		std::string clean = path;
		size_t q = target.find('?');
		while (clean.size() > 1 && clean[0] == '/' && clean[1] == '/')
			clean.erase(0, 1);
		response.headers["Location"] =
			encode_url(clean, true) + "/" + (q == std::string::npos ? "" : target.substr(q));
		return (301);
	}

	if (!has_index)
		return serve_directory_listing(directory, path, response);

	file_path = index_path;
	return 0;
}

int Router::read_static_file(const std::string &file_path, HTTPResponse &response)
{
	// Open the file in binary mode and read its contents into the response body.
	std::ifstream file(file_path.c_str(), std::ios::in | std::ios::binary);
	if (!file.is_open())
		return (403);

	file.seekg(0, std::ios::end);
	std::streamoff length = file.tellg();
	if (length < 0 || static_cast<std::streamoff>(static_cast<size_t>(length)) != length)
		return (500);
	file.seekg(0, std::ios::beg);
	response.body.resize(static_cast<size_t>(length));
	if (length > 0)
		file.read(&response.body[0], static_cast<std::streamsize>(length));
	if (!file)
		return (500);

	response.content_type = Socket::find_type(file_path);
	return (200);
}
