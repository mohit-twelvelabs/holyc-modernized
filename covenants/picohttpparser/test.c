/* Parses requests, responses, bad and partial input, and chunked bodies */
#include <stdio.h>
#include <string.h>
#include "picohttpparser.h"

static void request(const char *raw) {
    const char *method, *path;
    size_t method_len, path_len, nh = 8;
    int minor = -1;
    struct phr_header h[8];
    int r = phr_parse_request(raw, strlen(raw), &method, &method_len, &path,
                              &path_len, &minor, h, &nh, 0);
    printf("request %d", r);
    if (r > 0) {
        printf(" %.*s %.*s 1.%d", (int)method_len, method, (int)path_len, path, minor);
        for (size_t i = 0; i < nh; i++)
            printf(" [%.*s: %.*s]", (int)h[i].name_len, h[i].name,
                   (int)h[i].value_len, h[i].value);
    }
    printf("\n");
}

int main(void) {
    request("GET /index.html HTTP/1.1\r\nHost: templeos.org\r\nAccept: */*\r\n\r\n");
    request("POST /api?q=1 HTTP/1.0\r\nContent-Length: 5\r\nX-A:  b c \r\n\r\nhello");
    request("GET / HTTP/1.1\r\nHost: x\r\n");          /* partial: -2 */
    request("GET / HTTP/1.1\r\nHo\x01st: x\r\n\r\n");   /* bad: -1 */

    const char *res = "HTTP/1.1 404 Not Found\r\nServer: ark\r\n\r\n";
    int minor, status;
    const char *msg;
    size_t msg_len, nh = 4;
    struct phr_header h[4];
    int r = phr_parse_response(res, strlen(res), &minor, &status, &msg, &msg_len, h, &nh, 0);
    printf("response %d 1.%d %d %.*s %zu\n", r, minor, status, (int)msg_len, msg, nh);

    char body[] = "5\r\nhello\r\n6;ext=1\r\n world\r\n0\r\nTrailer: t\r\n\r\n";
    struct phr_chunked_decoder d;
    memset(&d, 0, sizeof d);
    size_t len = strlen(body);
    ssize_t left = phr_decode_chunked(&d, body, &len);
    printf("chunked %zd %zu '%.*s'\n", left, len, (int)len, body);
    return 0;
}
