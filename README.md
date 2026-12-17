*This project has been created as part of the 42 curriculum by wintoo, oaltansu*

# Webserv

## Description

Webserv is a project to build your own HTTP web server. A web server is an application that allows you to request specific information and receive that information in a format you expect. In order to do that we need to understand the language it uses to communicate. HTTP(HyperText Transfer Protocol) defines how a client asks for a resource and how the server answers.

### HTTP Request
Request line  |method |URL |Version    |
Header lines  |header field name:| value|
Blank line
Entity body

### HTTP Response
Status line  |version |status_code |phrase |
Header lines |header field name: value	   |
Blank line
Entity body

### HTTP Request Methods
HTTP methods define the operations that a client request on server resources.
GET Method
GET retrieves a representation of a resource. Query parameters can be included in the URL when required.
POST Method
POST submits data to a server for processing and is commonly used to create resources.
DELETE Method
DELETE requests the removal of a resource at a specified URL.

### HTTP Status Codes
Every time a client sends a request to the server, the server sends back a short code says how it went.
200	OK - The request is OK
404 Not Found - The requested page could not be found
405 Method Not Allowed - A request was made of a page using a request method not supported by that page

### Configuration files
A text-based file that defines the rules, settings, and behavior of a web server. It tells the server how to process incoming HTTP/HTTPS requests, where to find website files, how to secure connections, and how to route traffic.
config file: filename.conf 

### Common Gateway Interface (CGI)
CGI is a standard specification that lets web servers run external programs (often called CGI scripts) to handle HTTP or HTTPS requests and generate dynamic web content.

## Instructions

### 1. How to access the server from the terminal

#### server side:
- `make`
- `./webserv config_file`

#### client side:

Let url - `BASE="http://127.0.0.1:8080"`

1. GET — Retrieve resources
- Get homepage: `curl -i "$BASE/"`
- Get an image: `curl -s -D - -o /dev/null "$BASE/images/<image>"`
	(-o /dev/null is used to avoid printing binary image data in the terminal.)

2. POST — Submit data
- Send text file: `curl -i -X POST "$BASE/uploads/test.txt" -H "Content-Type: text/plain" -d "Text"`
- POST to GET-only location: `curl -i -X POST "$BASE/" -d "Hello"`  (Expected: 405 Method Not Allowed.)
- Upload an image: `curl -i -F "file=@www/images/<image>" "$BASE/uploads/"`
- Upload an image with file rename: `curl -i -F "file=@www/images/<image>;filename=<name>" "$BASE/uploads/"`

3. DELETE
- Delete uploaded file: `curl -i -X DELETE "$BASE/uploads/<file>"`

4. CGI
- python CGI: `curl -i $BASE/cgi/hello.py`
- PHP CGI: `curl -i $BASE/cgi/hello_bonus.php`

5. Connection handling
- Basic request: `curl -v $BASE/`
- Two requests, one connection: `curl -v $BASE/ $BASE/`
- 50 simultaneous connections: `( for i in $(seq 1 50); do curl -s -o /dev/null -w "%{http_code}\n" $BASE/ & done; wait ) 2>/dev/null | sort | uniq -c`
- Client disconnects mid-request, check the server is still alive:
`(printf "GET / HTTP/1.1\r\nHost: localhost\r\n"; sleep 10) | nc 127.0.0.1 8080`

6. Non-blocking I/O and event polling
- Slow sender while another client must still get a fast response
`(printf "GET / HTTP/1.1\r\n"; sleep 5; printf "Host: localhost\r\n\r\n") | nc 127.0.0.1 8080 & curl -s -o /dev/null -w "%{http_code} %{time_total}s\n" $BASE/`
- Slow reader on a big file while another client is served
`dd if=/dev/zero of=./www/big.bin bs=1M count=100`
`curl --limit-rate 50k -o /dev/null $BASE/big.bin & curl -s -o /dev/null -w "%{http_code}\n" $BASE/`

#### curl options

	  Option				Meaning
		-i			Display response headers and body
		-v			Display detailed request and response information
		-X			Specify the HTTP method
		-d			Send request data (defaults to POST)
		-F			Send multipart form data (defaults to POST)
		@filename	Read data from a file
		-H			Add a request header
		-o			Save response body to a file
		-D -		Print response headers
		-s			Silent mode
		-w			Display selected response information

### 2. How to access the server from the browser
- Start the server
- Open the browser
- Enter the server address in the URL bar - ip:port/url
for example: $BASE/

### 3. How to test with school tester
- Download cgi_tester, tester files from project page into the project folder
- Rename cgi_tester to cgi_test - `mv cgi_tester cgi_test`
- Give permission - `chmod +x tester cgi_test`
- Create a required directory as follow
`mkdir -p YoupiBanane/nop YoupiBanane/Yeah`
`echo "Test A" > YoupiBanane/youpi.bad_extension
echo "Test B" > YoupiBanane/youpi.bla
echo "Test C" > YoupiBanane/nop/youpi.bad_extension
echo "Test D" > YoupiBanane/nop/other.pouic
echo "Test E" > YoupiBanane/Yeah/not_happy.bad_extension`

- run the program with /config/tester.conf - `./webserv config/tester.conf`
- open a terminal and run this command - `./tester http://127.0.0.1:8082/`

### 4. Virtual host
- Create 2 servers with same listen but different server_name \
- server 1: \
server { \
	listen  127.0.0.1:8080; \
	server_name host1.com; \
} 

- server 2: \
server { \
	listen  127.0.0.1:8080; <br>
	server_name host2.com; \
}

- open a terminal and run curl -- resolve command \
`curl --resolve host1.com:8080:127.0.0.1 http://host1.com:8080/`

### 5. Siege
- Check if siege is installed `siege --version`
- siege [options] URL \
**options:** \
	-r REPS, number of times to run the test. \
	-c CONCURRENT users, default is 10 \
`siege -r 5 -c 10 $BASE/`

## Resources
- https://dev.to/dmytro_huz/building-your-own-web-server-part-1-theory-and-foundations-3kgo
- https://beej.us/guide/bgnet/html/split-wide/slightly-advanced-techniques.html#blocking
- https://nginx.org/en/docs/beginners_guide.html

### AI usage
- Asked AI to break down the overall project into smaller tasks and to-dos, making the implementation process easier to understand and organize.
- Used AI for most of the debugging
- Also used AI for testing the project.
