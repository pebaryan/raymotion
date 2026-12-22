// multipart.hpp -- splits a multipart/form-data body (RFC 7578) into its parts.
#pragma once
#include <string>
#include <vector>

namespace srv {

struct FormPart {
    std::string name;          // the form field
    std::string filename;      // empty for a plain field
    std::string contentType;
    std::string value;         // the field's text, or the file's bytes
};

namespace detail {

inline std::string lower(std::string s) {
    for (char& c : s) c = (char)(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

inline std::string trim(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return "";
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

// The value of `key` in a header such as: form-data; name="script"; filename="reel.as"
inline std::string headerParam(const std::string& header, const std::string& key) {
    // Parameter names are case-insensitive; lower() keeps every offset, so the value is still
    // read from `header` itself.
    const std::string hay = detail::lower(header);
    const std::string needle = detail::lower(key) + "=";
    for (size_t at = 0; (at = hay.find(needle, at)) != std::string::npos; at += needle.size()) {
        if (at != 0 && hay[at - 1] != ';' && hay[at - 1] != ' ') continue;
        const size_t start = at + needle.size();
        if (start < header.size() && header[start] == '"') {
            std::string out;
            for (size_t i = start + 1; i < header.size(); ++i) {
                if (header[i] == '\\' && i + 1 < header.size()) { out += header[++i]; continue; }
                if (header[i] == '"') break;
                out += header[i];
            }
            return out;
        }
        const size_t end = header.find(';', start);
        return trim(header.substr(start, end == std::string::npos ? std::string::npos : end - start));
    }
    return "";
}

} // namespace detail

// The boundary of a multipart/form-data content type ("" when it is not one).
inline std::string multipartBoundary(const std::string& contentType) {
    if (detail::lower(contentType).find("multipart/form-data") == std::string::npos) return "";
    return detail::headerParam(contentType, "boundary");
}

// Splits `body` on `boundary`. False with `error` set when it is malformed.
inline bool parseMultipart(const std::string& body, const std::string& boundary,
                           std::vector<FormPart>& out, std::string* error) {
    const std::string dash = "--" + boundary;
    size_t pos = body.find(dash);
    if (pos == std::string::npos) { *error = "no boundary in the body"; return false; }
    pos += dash.size();
    for (;;) {
        if (body.compare(pos, 2, "--") == 0) return true;                       // the closing delimiter
        if (body.compare(pos, 2, "\r\n") == 0) pos += 2;
        else if (pos < body.size() && body[pos] == '\n') pos += 1;
        else { *error = "malformed delimiter"; return false; }
        const size_t headEnd = body.find("\r\n\r\n", pos);
        if (headEnd == std::string::npos) { *error = "a part has no headers"; return false; }

        FormPart part;
        for (size_t at = pos; at < headEnd;) {
            size_t eol = body.find("\r\n", at);
            if (eol == std::string::npos || eol > headEnd) eol = headEnd;
            const std::string field = body.substr(at, eol - at);
            const size_t colon = field.find(':');
            if (colon != std::string::npos) {
                const std::string key = detail::lower(detail::trim(field.substr(0, colon)));
                const std::string value = detail::trim(field.substr(colon + 1));
                if (key == "content-disposition") {
                    part.name = detail::headerParam(value, "name");
                    part.filename = detail::headerParam(value, "filename");
                } else if (key == "content-type") {
                    part.contentType = value;
                }
            }
            at = eol + 2;
        }

        const size_t content = headEnd + 4;
        const size_t next = body.find("\r\n" + dash, content);
        if (next == std::string::npos) { *error = "the body is not terminated"; return false; }
        part.value = body.substr(content, next - content);
        out.push_back(std::move(part));
        pos = next + 2 + dash.size();
    }
}

} // namespace srv
