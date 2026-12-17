# Webserv Evaluation Notes

## GET Method — Retrieve information

GET retrieves a resource from the server. Our Router finds the requested file according to the configuration, reads its content and returns it with the correct HTTP status and MIME type.

### Main facts

- Retrieves HTML, CSS, images, text and other files.
- Can also retrieve dynamically generated CGI content.
- Normally does not modify the requested resource.
- Query parameters can be included in the URL.
- Successful response: `200 OK`.

### How GET works in webserv

1. Receive the requested URL.
2. Decode and validate the URL.
3. Find the matching location in the configuration.
4. Check whether GET is allowed.
5. Find and read the requested file.
6. Determine its content type.
7. Send the response to the client.

### Functions

**router.cpp**

| Function | Purpose |
|---|---|
| `get_url_path()` | Decode and validate the URL |
| `find_location()` | Find the most specific matching location |
| `is_method_allowed()` | Check permitted HTTP methods |
| `serve_static_file()` | Locate and serve the resource |
| `resolve_directory()` | Handle directories and index files |
| `read_static_file()` | Read actual file contents |

**http_response.cpp**

| Function | Purpose |
|---|---|
| `find_type()` | Determine the MIME type |

### What is a MIME type?

It tells the browser what kind of content it receives.

| Extension | MIME type |
|---|---|
| `.html` | `text/html` |
| `.css` | `text/css` |
| `.png` | `image/png` |
| `.jpg` | `image/jpeg` |
| `.txt` | `text/plain` |

---

## POST Method — Submit information

POST sends data to the server for processing.

### Main facts

- Sends information inside the request body.
- Used for forms, uploads and CGI processing.
- Can create resources or change server-side information.
- Does not always create a file.
- Can return different success codes depending on the operation.

### Functions

| Function | Purpose |
|---|---|
| `get_body_length()` | Determine how the request body is framed |
| `read_headers()` | Process headers and determine the body limit |
| `read_body()` | Receive the complete body |
| `decode_chunked_body()` | Decode chunked data |
| `handle_post()` | Decide how to process POST |
| `parse_multipart_file()` | Extract filename and file content |
| `save_upload_file()` | Save the actual file |

---

## Multipart Requests (`multipart/form-data`)

### 1. What is multipart?

`multipart/form-data` is a format used to send **multiple pieces of data within a single HTTP request body**, for example text fields and a file together.

Browsers use it automatically when a form has `enctype="multipart/form-data"` and a file input.

| Term | Meaning |
|---|---|
| `multipart/form-data` | Format of the entire request body |
| `boundary` | Separator between individual parts |
| `Content-Disposition` | Describes the form field |
| `name` | Name of the HTML input field |
| `filename` | Original name of the uploaded file |
| `Content-Type` | Type of content inside a part |
| `File data` | Actual bytes of the uploaded file |
| `\r\n` | HTTP line separator |

#### What is a boundary?

A boundary is a **separator** that helps the server identify where each part begins and ends.

- It is declared in the request header: `Content-Type: multipart/form-data; boundary=ABC123`
- In the body, every separator line is the boundary with `--` in front: `--ABC123`
- The final separator also has `--` at the end: `--ABC123--`

---

### 2. Structure of a multipart request

#### HTTP request headers

```
POST /uploads/ HTTP/1.1
Host: localhost:8080
Content-Type: multipart/form-data; boundary=ABC123
Content-Length: <size of the body>
```

An **empty line** separates the HTTP headers from the body.

#### HTTP request body

```
--ABC123
Content-Disposition: form-data; name="cat_name"

Cream
--ABC123
Content-Disposition: form-data; name="owner"

Alice
--ABC123
Content-Disposition: form-data; name="file"; filename="cream.png"
Content-Type: image/png

<actual binary image data of cream.png>
--ABC123--
```
The closing boundary `--ABC123--` marks the **end of the multipart body**.

**Each part has its own headers and content.**

---

### 3. How to read one part

```
--ABC123\r\n                                         <- boundary line
Content-Disposition: form-data; name="file"; ...\r\n <- part headers
Content-Type: image/png\r\n
\r\n                                                 <- blank line: headers end here
<content bytes>                                      <- the data
\r\n--ABC123...                                      <- next boundary
```

- A part with `filename="..."` is a **file**. A part with only `name="..."` is a **text field**.
- The `\r\n` right before a boundary belongs to the boundary, **not** to the content.
- File content is binary, so it can contain `\0`. Never treat it as a C string. Use `std::string` with explicit lengths.

---

### 4. How webserv handles it

```
POST /uploads/
      ↓
handle_post()            Identify multipart upload
      ↓
parse_multipart_file()   Extract filename and file bytes
      ↓
save_upload_file()       Write the file to the upload directory
      ↓
201 Created
```
---

## DELETE Method — Remove a resource

### How it works

```
DELETE /uploads/cat.png
        ↓
dispatch_request()
        ↓
delete_upload_file()
        ↓
upload_file_path()
        ↓
valid_upload_directory()
        ↓
stat() — Check the file
        ↓
std::remove() — Delete the file
        ↓
204 No Content
```

### Functions

| Function | Purpose |
|---|---|
| `upload_file_path()` | Construct and validate the upload path |
| `valid_upload_directory()` | Check the upload directory |
| `stat()` | Check whether the resource exists and is a regular file |
| `std::remove()` | Remove the file |

---

## File Upload

```
Select cat photo (register.html)    - POST /uploads/
        ↓
Identify multipart upload           - handle_post()
        ↓
Extract filename and image bytes    - parse_multipart_file()
        ↓
Write the image to www/uploads/     - save_upload_file()
        ↓
JS navigates to display on page     - 201 Created
```

### Status codes

| Status | Reason |
|---|---|
| 201 | File successfully created |
| 400 | Invalid multipart request (`Content-Type` must start with `multipart/form-data` and include a boundary; if it's missing, return 400) |
| 403 | Unsafe filename or inaccessible directory |
| 409 | File already exists |
| 413 | Request body too large |
| 500 | File-writing failure |

---

## CGI — Common Gateway Interface

### Functions

| Function | Purpose |
|---|---|
| `find_cgi_handler()` | Choose the interpreter |
| `make_script_path()` | Construct the script path |
| `validate_cgi_script()` | Check script accessibility and safety |
| `open_pipes()` | Create communication channels |
| `build_environment()` | Prepare request information |
| `start_cgi()` | Prepare and start CGI execution |
| `run_child()` | Redirect input/output and execute the interpreter |
| `register_child()` | Register the child and its pipes with the server |
| `handle_cgi_input()` | Send the POST body to CGI |
| `handle_cgi_output()` | Receive CGI output |
| `parse_cgi_response()` | Extract CGI headers and body |
| `reap_cgi_children()` | Collect finished child processes |
| `stop_cgi()` | Clean up CGI resources |

### CGI environment variables

| Variable | Information |
|---|---|
| `REQUEST_METHOD` | GET or POST |
| `QUERY_STRING` | Parameters after `?` |
| `CONTENT_LENGTH` | Actual body size |
| `CONTENT_TYPE` | Type of submitted data |
| `SCRIPT_NAME` | Script URL |
| `SCRIPT_FILENAME` | Script file argument |
| `PATH_INFO` | Additional path information |
| `SERVER_PROTOCOL` | HTTP version |
| `SERVER_PORT` | Server port, when obtained successfully |
| `HTTP_COOKIE` | Cookies received from the client |
| `HTTP_HOST` | Requested hostname |
| `REQUEST_URI` | Original request target |

### CGI status codes

| Status | Reason |
|---|---|
| 200 | Default successful CGI status |
| 302 | `Location` without an explicit status |
| 502 | Invalid CGI output or failed execution |
| 504 | CGI timeout |

### Why CGI uses 2 `pipe()` calls

**One pipe for input**

```
Webserv (Parent)        ->  CGI (Child)
fd[1] — Write           ->  fd[0] — Read (stdin)
```

**One pipe for output**

```
CGI (Child)                  ->  Webserv (Parent)
fd[1] — Write (stdout)       ->  fd[0] — Read
```

If only one pipe were used, there would be no way to return the CGI result to Webserv, and vice versa: no way to send the POST body to CGI.

---

## Bonus Part I — Cookies and Sessions

Cookies and sessions allow the server to recognize returning clients.

- **Cookie** — stored in the browser
- **Session** — stored in the server

### Session variables

| Variable | Purpose |
|---|---|
| `visits` | Stores the counter |
| `expires` | Stores the expiration time |
| `csrf` | Protects session-changing requests |

### Functions

| Function | Purpose |
|---|---|
| `handle()` | Entry point for session requests |
| `handleGet()` | Create or retrieve a session |
| `handlePost()` | Process increment or logout |
| `randomToken()` | Generate unpredictable tokens |
| `readCookie()` | Extract and validate the session ID |
| `formValue()` | Extract submitted form values |
| `secureEqual()` | Compare CSRF tokens |
| `cookieHeader()` | Generate `Set-Cookie` |
| `removeExpired()` | Remove expired sessions |
| `renderPage()` | Generate session HTML |

---

## Bonus Part II — Multiple CGI Types

### How does Webserv choose the interpreter?

1. Receive the requested URL.
2. Find the matching CGI location.
3. Identify the configured script extension.
4. Find the associated interpreter in `cgi_store`.
5. Execute it using `execve()`.

The CGI interpreter is decided according to the configured file extension.

---

## What is `poll()`?

`poll()` monitors multiple file descriptors and reports which ones are ready for an operation.

| Event | Meaning |
|---|---|
| `POLLIN` | Ready to read |
| `POLLOUT` | Ready to write |
| `POLLHUP` | Connection or pipe hang-up |
| `POLLERR` | Error |
| `POLLNVAL` | Invalid descriptor |

### Implementation

- One main `poll()` loop.
- Non-blocking listening and client sockets.
- Non-blocking CGI parent pipe ends.
- Separate child processes for CGI.
- Partial reads and writes tracked using client state.
- Timeouts prevent clients and CGI from waiting indefinitely.
- Responses use `Connection: close`.
