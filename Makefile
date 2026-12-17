# **************************************************************************** #
#                                                                              #
#                                                         :::      ::::::::    #
#    Makefile                                           :+:      :+:    :+:    #
#                                                     +:+ +:+         +:+      #
#    By: wintoo <wintoo@student.42.fr>              +#+  +:+       +#+         #
#                                                 +#+#+#+#+#+   +#+            #
#    Created: 2026/10/27 16:10:51 by wintoo            #+#    #+#              #
#    Updated: 2026/12/11 15:52:14 by wintoo           ###   ########.fr        #
#                                                                              #
# **************************************************************************** #

NAME 	 = webserv
CXX 	 = c++
CXXFLAGS = -Wall -Wextra -Werror -std=c++98

SRC_DIR  = src
OBJ_DIR  = obj
INC_DIR  = include

SRCS = $(SRC_DIR)/main.cpp \
       $(SRC_DIR)/connect.cpp \
       $(SRC_DIR)/config.cpp \
       $(SRC_DIR)/http_request.cpp \
       $(SRC_DIR)/http_response.cpp \
       $(SRC_DIR)/router.cpp \
	   $(SRC_DIR)/cgi.cpp \
	   $(SRC_DIR)/session_bonus.cpp

HEADERS = $(INC_DIR)/Config.hpp \
          $(INC_DIR)/Router.hpp \
          $(INC_DIR)/Socket.hpp \
		  $(INC_DIR)/Cgi.hpp \
		  $(INC_DIR)/SessionManager.hpp

OBJS = $(patsubst $(SRC_DIR)/%.cpp,$(OBJ_DIR)/%.o,$(SRCS))

all: $(NAME)

$(NAME): $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(NAME)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp $(HEADERS) | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -I$(INC_DIR) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

clean:
	rm -rf $(OBJ_DIR)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re
