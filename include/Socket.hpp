#ifndef SOCKET_HPP
#define SOCKET_HPP

#include "Config.hpp"
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <poll.h>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <ctime>

enum ChunkState
{
	CHUNK_SIZE,
	CHUNK_DATA,
	CHUNK_CRLF,
	CHUNK_TRAILERS
};

struct ClientState
{
	std::string	input;
	std::string	output;
	std::string	headers;      // Stores the original request headers
	std::string	decoded_body; // Stores the actual file data without chunk markers
	std::string	cgi_output;
	std::string	cgi_body;
	pid_t		cgi_pid;
	int			cgi_fd;
	int			cgi_stdin_fd;
	size_t		cgi_sent;
	bool		cgi_eof;
	bool		cgi_exited;
	bool		cgi_ok;
	bool		cgi_headers_done;
	std::time_t	last_activity;
	std::time_t	cgi_started;
	size_t		sent;
	size_t		header_size;
	size_t		body_length;
	size_t		max_body;
	size_t		chunk_remaining; // Number of bytes still needed for the current chunk
	size_t		trailer_bytes;
	ChunkState	chunk_state; // Tracks which part of the chunk we're processing
	bool		headers_done;      // Track request processing
	int			server_index;
	int			listener_fd;
	bool		chunked;           // Track request processing

	ClientState()
	    : cgi_pid(-1), cgi_fd(-1), cgi_stdin_fd(-1), cgi_sent(0), cgi_eof(false), cgi_exited(false),
	      cgi_ok(false), cgi_headers_done(false), last_activity(std::time(NULL)), cgi_started(0),
	      sent(0), header_size(0), body_length(0), max_body(0), chunk_remaining(0),
	      trailer_bytes(0), chunk_state(CHUNK_SIZE), headers_done(false), server_index(-1), listener_fd(-1), chunked(false)
	{
	}
};

struct HTTPMessage
{
	std::string method;
	std::string target;
	std::string version;
	std::string body;
	std::map<std::string, std::string> headers;
};

struct HTTPResponse
{
	int status;
	HTTPResponse() : status(200)
	{
	}
	std::string version;
	std::string body;
	std::string content_type;
	std::map<std::string, std::string> headers;
	std::vector<std::pair<std::string, std::string> > extra_headers;
};

enum Status
{
	OK = 200,
	BAD_REQUEST = 400,
	METHOD_NOT_ALLOWED = 405,
	NOT_FOUND = 404
};

class RequestParser
{
	public:
		static int get_body_length(const std::string& raw, size_t header_end, size_t& length,
								bool& chunked);
		static int decode_chunked_body(ClientState& c, size_t max_body);
		static int parse_multipart_file(const std::string& type, const std::string& body,
										std::string& filename, std::string& content);
		static void parse_request(const std::string& raw_request, HTTPMessage& request);
		static int validate_request(HTTPMessage& request);

	private:
		enum
		{
			CHUNK_CONTINUE = -1
		};
		static bool valid_header_name(const std::string& name);
		static std::string trim_spaces(const std::string& s);
		static std::string lowercase(std::string s);
		static bool parse_framing_header(const std::string& raw, size_t pos, size_t end,
										std::string& name, std::string& value);
		static int read_chunk_size(ClientState& c, size_t max_body);
		static int read_chunk_trailer(ClientState& c);
		static int parse_boundary(const std::string& type, std::string& boundary);
		static int parse_disposition(const std::string& value, std::string& filename);
		static int parse_part_headers(const std::string& body, size_t header_start, size_t header_end,
									std::string& filename);
		static bool parse_request_line(const std::string& request_line, HTTPMessage& request);
};

class Socket
{
	public:
		static std::string find_type(std::string root_path);
		static std::string build_response(HTTPResponse& response, serverCfg& server);

	private:
		static std::string get_status_msg(int status);
		static std::string get_error_body(int status);
		static bool load_error_file(HTTPResponse& response, serverCfg& server);
};

#endif
