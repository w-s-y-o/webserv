#ifndef CGI_HPP
# define CGI_HPP

#include "Socket.hpp"

class Cgi
{
	public:
		bool	find_cgi_handler(const locationCfg &location, const std::string &path,
							std::string &interpreter, size_t &script_end);
		int		start_cgi(const locationCfg &loc, const std::string &path, const std::string &interpreter,
					size_t script_end, const HTTPMessage &request, ClientState &client,
					std::vector<pollfd> &pfds, int client_fd);
		int		parse_cgi_response(const std::string &raw, HTTPResponse &response);
		void	track_killed_cgi(pid_t pid);
		void	reap_cgi_children(std::map<int, ClientState> &clients);

	private:
		struct HeaderState
		{
			bool	has_type, has_status, has_location, has_length;
			size_t	declared_length;
			HeaderState()
				: has_type(false), has_status(false), has_location(false), has_length(false),
				declared_length(0)
			{
			}
		};
		std::vector<pid_t>	canceled_cgi;

		std::string	make_script_path(const locationCfg &loc, const std::string &path);
		int			validate_cgi_script(const std::string &script);
		std::string	lowercase_cgi(std::string str);
		bool		valid_cgi_header_name(const std::string &name);
		int			open_pipes(int input[2], int output[2]);
		void		build_environment(const locationCfg &loc, const std::string &path,
							const std::string &script_url, const std::string &path_info,
							const std::string &script_arg, const std::string &query,
							const HTTPMessage &request, int client_fd,
							std::vector<std::string> &values);
		void		run_child(const std::string &interpreter, const std::string &script_arg,
							const std::string &work_dir, int input[2], int output[2],
							const std::vector<pollfd> &pfds, std::vector<char *> &env);
		void		register_child(pid_t pid, int input[2], int output[2], const HTTPMessage &request,
							ClientState &client, std::vector<pollfd> &pfds);
		int			apply_header(const std::string &key, const std::string &name, const std::string &value,
						HTTPResponse &parsed, HeaderState &state);
		void		reap_canceled();
};

#endif
