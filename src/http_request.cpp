#include "Socket.hpp"
#include <limits>
#include <algorithm>

bool RequestParser::valid_header_name(const std::string &name)
{
	const std::string special = "!#$%&'*+-.^_`|~";

	if (name.empty())
		return (false);
	for (size_t i = 0; i < name.size(); i++)
	{
		char c = name[i];

		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			special.find(c) != std::string::npos)
			continue;
		return (false);
	}
	return (true);
}

// Returns the length of the request body and whether it is chunked.
// Request body means the data sent after the headers in an HTTP request.
int RequestParser::get_body_length(const std::string &raw, size_t header_end, size_t &length,
								   bool &chunked)
{
	bool has_length = false;
	bool has_encoding = false;
	bool has_host = false;
	std::string encoding_value;
	// Find the end of the headers, which is marked by a double CRLF ("\r\n\r\n").
	size_t pos = raw.find("\r\n");

	length = 0;
	chunked = false;
	if (pos == std::string::npos || pos >= header_end)
		return (400);
	pos += 2;
	// Find "Content-Length" and "Transfer-Encoding" through the headers.
	while (pos < header_end)
	{
		size_t end = raw.find("\r\n", pos);
		if (end == std::string::npos || end > header_end)
			return (400);

		std::string name, value;
		// Parse the header line into a name and value.
		if (!parse_framing_header(raw, pos, end, name, value))
			return 400;
		
		if (name == "host")
		{
			if (has_host || value.empty())
				return 400;
			has_host = true;
		}
		else if (name == "content-length")
		{
			if (has_length || value.empty())
				return 400;
			has_length = true;
			for (size_t i = 0; i < value.size(); ++i)
			{
				if (value[i] < '0' || value[i] > '9')
					return 400;

				size_t digit = value[i] - '0';
				if (length > (std::numeric_limits<size_t>::max() - digit) / 10)
					return 400;
				length = length * 10 + digit;
			}
		}
		else if (name == "transfer-encoding")
		{
			if (has_encoding || value.empty())
				return 400;
			has_encoding = true;
			for (size_t j = 0; j < value.size(); ++j)
				value[j] = static_cast<char>(std::tolower(static_cast<unsigned char>(value[j])));
			encoding_value = value;
		}
		pos = end + 2;
	}
	if (!has_host || (has_encoding && has_length))
		return 400;
	if (has_encoding && encoding_value != "chunked")
		return 501;
	chunked = has_encoding;
	return (200);
}

int RequestParser::decode_chunked_body(ClientState &c, size_t max_body)
{
	// Decode the chunked body in c.input and store the decoded data in c.decoded_body.
	for (;;)
	{
		if (c.chunk_state == CHUNK_SIZE)
		{
			int status = read_chunk_size(c, max_body);
			if (status != 200)
				return status;
		}
		else if (c.chunk_state == CHUNK_DATA) // Chunk data
		{
			size_t take = std::min(c.chunk_remaining, c.input.size());

			c.decoded_body.append(c.input, 0, take);
			c.input.erase(0, take);
			c.chunk_remaining -= take;
			if (c.chunk_remaining != 0)
				return 0;
			c.chunk_state = CHUNK_CRLF;
		}
		else if (c.chunk_state == CHUNK_CRLF) // Chunk-data CRLF
		{
			if (c.input.empty())
				return 0;
			if (c.input[0] != '\r')
				return 400;
			if (c.input.size() == 1)
				return 0;
			if (c.input[1] != '\n')
				return 400;
			c.input.erase(0, 2);
			c.chunk_state = CHUNK_SIZE;
		}
		else
		{
			int status = read_chunk_trailer(c);
			if (status != CHUNK_CONTINUE)
				return status;
		}
	}
}

std::string RequestParser::trim_spaces(const std::string &s)
{
	size_t first = s.find_first_not_of(" \t");
	if (first == std::string::npos)
		return "";
	size_t last = s.find_last_not_of(" \t");
	return (s.substr(first, last - first + 1));
}

std::string RequestParser::lowercase(std::string s)
{
	for (size_t i = 0; i < s.size(); ++i)
		s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
	return (s);
}

int RequestParser::parse_multipart_file(const std::string &type, const std::string &body,
										std::string &filename, std::string &content)
{
	std::string boundary;
	if (parse_boundary(type, boundary) != 200)
		return 400;

	std::string open = "--" + boundary + "\r\n";
	if (body.compare(0, open.size(), open) != 0)
		return (400);

	size_t header_end = body.find("\r\n\r\n", open.size());
	if (header_end == std::string::npos || header_end - open.size() > 8192)
		return (400);

	if (parse_part_headers(body, open.size(), header_end, filename) != 200)
		return 400;

	size_t data_start = header_end + 4;
	std::string closing = "\r\n--" + boundary + "--";
	size_t data_end = body.find("\r\n--" + boundary, data_start);
	size_t after;

	if (data_end == std::string::npos || body.compare(data_end, closing.size(), closing) != 0)
		return (400);
	after = data_end + closing.size();
	if (after != body.size() && !(after + 2 == body.size() && body.compare(after, 2, "\r\n") == 0))
		return (400);
	content = body.substr(data_start, data_end - data_start);
	return (200);
}

void RequestParser::parse_request(const std::string &raw_request, HTTPMessage &request)
{
	size_t pos;
	std::string request_line;

	pos = raw_request.find("\r\n");
	if (pos != std::string::npos)
	{
		request_line = raw_request.substr(0, pos);
	}

	if (!parse_request_line(request_line, request))
		return;

	std::string header;
	std::string temp;
	std::string value;
	std::string key;
	size_t header_pos = raw_request.find("\r\n\r\n");

	if (header_pos != std::string::npos)
	{
		header = raw_request.substr(pos + 2, header_pos - pos - 2);
		std::stringstream hss(header);
		while (getline(hss, temp))
		{
			if (!temp.empty() && temp[temp.size() - 1] == '\r')
				temp.erase(temp.size() - 1);

			size_t colon_pos = temp.find(":");

			if (colon_pos != std::string::npos)
			{
				key = temp.substr(0, colon_pos);
				for (size_t i = 0; i < key.size(); ++i)
					key[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(key[i])));
				value = temp.substr(colon_pos + 1);
				if (!value.empty() && value[0] == ' ')
					value.erase(0, 1);
				request.headers[key] = value;
			}
		}
	}
	if (header_pos != std::string::npos)
		request.body = raw_request.substr(header_pos + 4);
}

int RequestParser::validate_request(HTTPMessage &request)
{
	if (request.target.empty() || request.method.empty() || request.version.empty())
	{
		return (400);
	}
	if (request.target.size() > 1 && request.target[0] == '/' && request.target[1] == '/')
	{
		request.target.erase(0, 1);
	}
	if (request.method == "HEAD")
		return (405); // The method is recognized but not permitted for the resource.
	if (request.method != "GET" && request.method != "POST" && request.method != "DELETE")
	{
		return (501); // The server does not implement the requested functionality.
	}
	if (request.version != "HTTP/1.1")
	{
		if (request.version.compare(0, 5, "HTTP/") == 0)
			return (505);
		return (400);
	}
	return (200);
}

bool RequestParser::parse_framing_header(const std::string &raw, size_t pos, size_t end,
										 std::string &name, std::string &value)
{
	std::string line = raw.substr(pos, end - pos);
	size_t colon = line.find(':');

	if (line.find_first_of("\r\n") != std::string::npos || line.find('\0') != std::string::npos)
		return false;
	if (colon == std::string::npos || colon == 0)
		return false;
	if (!valid_header_name(line.substr(0, colon)))
		return false;

	name = line.substr(0, colon);

	for (size_t i = 0; i < name.size(); ++i)
		name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));

	value = line.substr(colon + 1);
	size_t begin = value.find_first_not_of(" \t");

	if (begin != std::string::npos)
	{
		size_t last = value.find_last_not_of(" \t");
		value = value.substr(begin, last - begin + 1);
	}
	else
		value.clear();
	return true;
}

int RequestParser::read_chunk_size(ClientState &c, size_t max_body)
{
	const size_t max_line = 1024;
	size_t end = c.input.find("\r\n");

	if (end == std::string::npos)
		return c.input.size() > max_line ? 400 : 0;
	if (end > max_line)
		return 400;

	std::string line = c.input.substr(0, end);
	size_t semi = line.find(';');
	std::string hex = line.substr(0, semi);

	if (hex.empty())
		return 400;
	if (semi != std::string::npos)
	{
		if (semi + 1 == line.size())
			return 400;
		for (size_t j = semi + 1; j < line.size(); ++j)
			if (line[j] < 32 || line[j] > 126)
				return 400;
	}

	size_t count = 0;

	for (size_t j = 0; j < hex.size(); ++j)
	{
		int d;

		if (hex[j] >= '0' && hex[j] <= '9')
			d = hex[j] - '0';
		else if (hex[j] >= 'a' && hex[j] <= 'f')
			d = hex[j] - 'a' + 10;
		else if (hex[j] >= 'A' && hex[j] <= 'F')
			d = hex[j] - 'A' + 10;
		else
			return 400;
		if (count > (std::numeric_limits<size_t>::max() - static_cast<size_t>(d)) / 16)
			return 413;
		count = count * 16 + static_cast<size_t>(d);
	}
	if (count > max_body - c.decoded_body.size())
		return 413;
	c.input.erase(0, end + 2);
	c.chunk_remaining = count;
	c.chunk_state = count == 0 ? CHUNK_TRAILERS : CHUNK_DATA;
	return 200;
}

int RequestParser::read_chunk_trailer(ClientState &c)
{
	const size_t max_trailers = 8192;
	size_t end = c.input.find("\r\n");

	if (end == std::string::npos)
		return c.trailer_bytes + c.input.size() > max_trailers ? 400 : 0;
	if (c.trailer_bytes + end + 2 > max_trailers)
		return 400;
	c.trailer_bytes += end + 2;
	if (end == 0)
	{
		c.input.erase(0, 2);
		return c.input.empty() ? 200 : 400;
	}

	std::string line = c.input.substr(0, end);
	size_t colon = line.find(':');

	if (colon == std::string::npos || !valid_header_name(line.substr(0, colon)))
		return 400;

	std::string name = line.substr(0, colon);

	for (size_t j = 0; j < name.size(); ++j)
		name[j] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[j])));
	if (name == "content-length" || name == "transfer-encoding" || name == "host")
		return 400;
	for (size_t j = colon + 1; j < line.size(); ++j)
		if ((static_cast<unsigned char>(line[j]) < 32 && line[j] != '\t') || line[j] == 127)
			return 400;
	c.input.erase(0, end + 2);
	return CHUNK_CONTINUE;
}

int RequestParser::parse_boundary(const std::string &type, std::string &boundary)
{
	size_t semi = type.find(';');

	if (semi == std::string::npos ||
		lowercase(trim_spaces(type.substr(0, semi))) != "multipart/form-data")
		return (400);

	size_t pos = semi + 1;
	while (pos < type.size())
	{
		size_t next = type.find(';', pos);
		std::string param = trim_spaces(type.substr(pos, next - pos));
		size_t eq = param.find('=');

		if (eq == std::string::npos)
			return (400);
		if (lowercase(trim_spaces(param.substr(0, eq))) == "boundary")
		{
			if (!boundary.empty())
				return (400);
			boundary = trim_spaces(param.substr(eq + 1));
			if (boundary.size() >= 2 && boundary[0] == '"' && boundary[boundary.size() - 1] == '"')
				boundary = boundary.substr(1, boundary.size() - 2);
		}
		if (next == std::string::npos)
			break;
		pos = next + 1;
	}
	if (boundary.empty() || boundary.size() > 70)
		return (400);

	const std::string safe = "'()+_,-./:=?";

	for (size_t i = 0; i < boundary.size(); ++i)
	{
		unsigned char c = static_cast<unsigned char>(boundary[i]);
		if (!std::isalnum(c) && safe.find(c) == std::string::npos)
			return (400);
	}

	return 200;
}

int RequestParser::parse_disposition(const std::string &value, std::string &filename)
{

	size_t delim = value.find(';');
	bool got_name = false;
	bool got_filename = false;
	size_t from;

	if (delim == std::string::npos || lowercase(trim_spaces(value.substr(0, delim))) != "form-data")
		return (400);
	from = delim + 1;
	while (from < value.size())
	{
		size_t next = value.find(';', from);
		std::string p = trim_spaces(value.substr(from, next - from));
		size_t eq = p.find('=');
		std::string k; // Key
		std::string v; // Value

		if (eq == std::string::npos)
			return (400);
		k = lowercase(trim_spaces(p.substr(0, eq)));
		v = trim_spaces(p.substr(eq + 1));
		if (v.size() < 2 || v[0] != '"' || v[v.size() - 1] != '"')
			return (400);
		v = v.substr(1, v.size() - 2);
		if (k == "name" && !got_name && v == "file")
			got_name = true;
		else if (k == "filename" && !got_filename)
		{
			got_filename = true;
			filename = v;
		}
		else
			return (400);
		if (next == std::string::npos)
			break;
		from = next + 1;
	}
	if (!got_name || !got_filename || filename.empty())
		return (400);
	return 200;
}

int RequestParser::parse_part_headers(const std::string &body, size_t header_start,
									  size_t header_end, std::string &filename)
{

	bool disposition = false;
	size_t pos = header_start;
	while (pos < header_end)
	{
		size_t end = body.find("\r\n", pos);
		if (end == std::string::npos || end > header_end)
			return (400);

		std::string line = body.substr(pos, end - pos);
		size_t colon = line.find(':');
		if (colon == std::string::npos || !valid_header_name(line.substr(0, colon)))
			return (400);
		for (size_t j = 0; j < line.size(); ++j)
		{
			unsigned char c = static_cast<unsigned char>(line[j]);
			if ((c < 32 && c != '\t') || c == 127)
				return (400);
		}

		std::string key = lowercase(line.substr(0, colon));
		if (key == "content-disposition")
		{
			if (disposition)
				return (400);
			disposition = true;

			if (parse_disposition(trim_spaces(line.substr(colon + 1)), filename) != 200)
				return 400;
		}
		else if (key != "content-type")
			return (400);
		pos = end + 2;
	}
	if (!disposition)
		return (400);

	return 200;
}

bool RequestParser::parse_request_line(const std::string &request_line, HTTPMessage &request)
{

	size_t first = request_line.find(' ');
	size_t second = request_line.find(' ', first + 1);

	if (first == std::string::npos || first == 0 || second == std::string::npos ||
		second == first + 1 || second == request_line.size() - 1 ||
		request_line.find(' ', second + 1) != std::string::npos ||
		request_line.find_first_of("\t\r\n") != std::string::npos)
	{
		request.method.clear();
		return false;
	}
	request.method = request_line.substr(0, first);
	request.target = request_line.substr(first + 1, second - first - 1);
	request.version = request_line.substr(second + 1);

	return true;
}
