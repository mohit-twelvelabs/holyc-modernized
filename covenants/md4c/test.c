/* Renders a page of Markdown with md4c's HTML renderer */
#include <stdio.h>
#include <string.h>
#include "md4c-html.h"

static void out(const MD_CHAR *text, MD_SIZE size, void *u) {
    (void)u;
    fwrite(text, 1, size, stdout);
}

static const char *page =
    "# In the beginning\n\n"
    "Was the *Word*, and the **Word** was `code`.\n\n"
    "- one\n- two\n  - three\n\n"
    "1. first\n2. second\n\n"
    "> a quote with [a link](https://templeos.org \"Temple\")\n\n"
    "```c\nint main(void) { return 0; }\n```\n\n"
    "| a | b |\n|---|--:|\n| 1 | 2 |\n\n"
    "~~gone~~ &amp; &copy; &#x41; <b>raw</b>\n\n"
    "Line one  \nline two\\\nline three\n\n"
    "---\n\n![img](x.png) www.example.com\n";

int main(void) {
    int rc = md_html(page, (MD_SIZE)strlen(page), out, NULL,
                     MD_DIALECT_GITHUB, 0);
    printf("rc %d\n", rc);
    return rc;
}
