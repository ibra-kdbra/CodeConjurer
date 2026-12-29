#include "core/template.hpp"

#include <algorithm>
#include <utility>

#include "core/filters.hpp"
#include "core/text.hpp"

namespace cgen {

TemplateError::TemplateError(std::string_view file, std::size_t line, std::size_t column,
                             const std::string& reason)
    : Failure(printable(file) + ":" + std::to_string(line) + ":" + std::to_string(column) + ": " + reason) {}

void Values::add_text(const std::string& name, std::string value) {
    Value entry;
    entry.kind = Kind::text;
    entry.text = std::move(value);
    values_[name] = std::move(entry);
}

void Values::add_free_text(const std::string& name, std::string value) {
    Value entry;
    entry.kind = Kind::free_text;
    entry.text = std::move(value);
    values_[name] = std::move(entry);
}

void Values::add_condition(const std::string& name, bool value) {
    Value entry;
    entry.kind = Kind::condition;
    entry.is_true = value;
    values_[name] = std::move(entry);
}

void Values::add_list(const std::string& name, std::vector<std::string> fields, std::vector<Item> items) {
    Value entry;
    entry.kind = Kind::list;
    entry.fields = std::move(fields);
    entry.items = std::move(items);
    values_[name] = std::move(entry);
}

namespace {

enum class NodeKind { text, value, field, open, open_inverted, close };

}  // namespace

// A template is a flat list of nodes. An opening node knows the place of its closing node.
struct TemplateNode {
    NodeKind kind = NodeKind::text;
    std::string_view text;          // text itself, or the name of a field
    const Values::Value* value = nullptr;
    std::vector<Filter> filters;
    std::size_t partner = 0;
};

class TemplateReader {
public:
    TemplateReader(std::string_view source, std::string_view file, const Values& values)
        : source_(source), file_(file), values_(values) {}

    std::vector<TemplateNode> read() {
        std::size_t text_begin = 0;
        for (;;) {
            std::size_t begin = source_.find("{{", text_begin);
            if (begin == std::string_view::npos) {
                break;
            }
            // Of three braces the last two belong to the tag: ${{{name}}} gives ${value}.
            while (begin + 2 < source_.size() && source_[begin + 2] == '{') {
                ++begin;
            }
            tag_begin_ = begin;
            const std::size_t content_begin = begin + 2;
            const std::size_t content_end = source_.find("}}", content_begin);
            if (content_end == std::string_view::npos) {
                fail(begin, "the tag is not closed with }}");
            }
            const std::string_view content = source_.substr(content_begin, content_end - content_begin);
            std::size_t next = content_end + 2;

            const char first = content.empty() ? '\0' : content.front();
            if (first == '#' || first == '^' || first == '/' || first == '!') {
                std::size_t text_end = begin;
                skip_own_line(text_begin, text_end, next);
                add_text(text_begin, text_end);
                read_section_tag(first, content);
            } else {
                add_text(text_begin, begin);
                read_value_tag(content);
            }
            text_begin = next;
        }
        add_text(text_begin, source_.size());

        if (!open_.empty()) {
            fail(open_.back().position, "the section " + quoted(open_.back().name) + " is not closed");
        }
        return std::move(nodes_);
    }

private:
    struct OpenSection {
        std::string name;
        std::size_t position;
        std::size_t node;
        const Values::Value* list;  // set inside the items of a list
    };

    [[noreturn]] void fail(std::size_t position, const std::string& reason) const {
        const std::string_view before = source_.substr(0, position);
        const auto line = static_cast<std::size_t>(std::count(before.begin(), before.end(), '\n')) + 1;
        const std::size_t line_begin = before.rfind('\n') == std::string_view::npos ? 0 : before.rfind('\n') + 1;
        throw TemplateError(file_, line, position - line_begin + 1, reason);
    }
    [[noreturn]] void fail(const std::string& reason) const { fail(tag_begin_, reason); }

    // A section tag or comment that is alone in its line takes the line with it.
    void skip_own_line(std::size_t text_begin, std::size_t& text_end, std::size_t& next) const {
        std::size_t line_begin = text_end;
        while (line_begin > text_begin && is_blank(source_[line_begin - 1])) {
            --line_begin;
        }
        if (line_begin > 0 && source_[line_begin - 1] != '\n') {
            return;
        }
        std::size_t line_end = next;
        while (line_end < source_.size() && is_blank(source_[line_end])) {
            ++line_end;
        }
        if (line_end < source_.size() && source_[line_end] != '\n') {
            return;
        }
        text_end = line_begin;
        next = std::min(line_end + 1, source_.size());
    }

    void add_text(std::size_t begin, std::size_t end) {
        if (begin < end) {
            TemplateNode node;
            node.text = source_.substr(begin, end - begin);
            nodes_.push_back(std::move(node));
        }
    }

    std::string_view read_name(std::string_view text) const {
        const std::string_view name = trim(text);
        const bool valid = !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
            return is_letter(c) || is_digit(c) || c == '_';
        });
        if (!valid) {
            fail(name.empty() ? std::string("the tag has no name") : quoted(name.substr(0, 80)) + " is not a name");
        }
        return name;
    }

    const Values::Value& find_value(std::string_view name) const {
        const auto found = values_.values_.find(name);
        if (found == values_.values_.end()) {
            fail("unknown value " + quoted(name));
        }
        return found->second;
    }

    void read_section_tag(char type, std::string_view content) {
        if (type == '!') {
            return;
        }
        const std::string_view name = read_name(content.substr(1));
        if (type == '/') {
            close_section(name);
            return;
        }

        const Values::Value& value = find_value(name);
        const bool is_list = value.kind == Values::Kind::list;
        if (open_.size() == max_template_depth) {
            fail("more than " + std::to_string(max_template_depth) + " sections inside each other");
        }
        const Values::Value* list = type == '#' && is_list ? &value : nullptr;
        for (const OpenSection& section : open_) {
            if (list != nullptr && section.list == list) {
                fail("the list " + quoted(name) + " is repeated inside itself");
            }
        }
        open_.push_back({std::string(name), tag_begin_, nodes_.size(), list});

        TemplateNode node;
        node.kind = type == '#' ? NodeKind::open : NodeKind::open_inverted;
        node.value = &value;
        nodes_.push_back(std::move(node));
    }

    void close_section(std::string_view name) {
        if (open_.empty()) {
            fail("the section " + quoted(name) + " is closed, but was not opened");
        }
        if (open_.back().name != name) {
            fail("the section " + quoted(name) + " is closed, but " + quoted(open_.back().name) +
                 " has to be closed first");
        }
        TemplateNode node;
        node.kind = NodeKind::close;
        node.partner = open_.back().node;
        nodes_[open_.back().node].partner = nodes_.size();
        nodes_.push_back(std::move(node));
        open_.pop_back();
    }

    void read_value_tag(std::string_view content) {
        TemplateNode node;
        std::size_t end = content.find('|');
        const std::string_view name = read_name(content.substr(0, end));
        while (end != std::string_view::npos) {
            const std::size_t begin = end + 1;
            end = content.find('|', begin);
            const std::string_view filter =
                trim(content.substr(begin, end == std::string_view::npos ? end : end - begin));
            node.filters.push_back(find_filter(filter));
            if (node.filters.back() == nullptr) {
                fail("unknown filter " + quoted(filter.substr(0, 80)));
            }
        }

        if (name == "lbrace") {
            if (!node.filters.empty()) {
                fail("'lbrace' has no filter");
            }
            node.text = "{{";
            nodes_.push_back(std::move(node));
            return;
        }

        // Inside of a list the fields of its items come first.
        for (auto section = open_.rbegin(); section != open_.rend(); ++section) {
            if (section->list != nullptr) {
                const auto& fields = section->list->fields;
                if (std::find(fields.begin(), fields.end(), name) != fields.end()) {
                    node.kind = NodeKind::field;
                    node.text = name;
                    node.value = section->list;
                    nodes_.push_back(std::move(node));
                    return;
                }
            }
        }

        const Values::Value& value = find_value(name);
        if (value.kind == Values::Kind::condition || value.kind == Values::Kind::list) {
            fail(quoted(name) + " has no text; it can only be used as {{#" + std::string(name) + "}}");
        }
        if (value.kind == Values::Kind::free_text && node.filters.empty()) {
            fail(quoted(name) + " can contain any character and needs a filter, for example {{" +
                 std::string(name) + "|markdown}}");
        }
        node.kind = NodeKind::value;
        node.value = &value;
        nodes_.push_back(std::move(node));
    }

    std::string_view source_;
    std::string_view file_;
    const Values& values_;
    std::vector<TemplateNode> nodes_;
    std::vector<OpenSection> open_;
    std::size_t tag_begin_ = 0;
};

class TemplateWriter {
public:
    TemplateWriter(const std::vector<TemplateNode>& nodes, std::string_view file) : nodes_(nodes), file_(file) {}

    std::string write() {
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const TemplateNode& node = nodes_[i];
            switch (node.kind) {
                case NodeKind::text:
                    append(std::string(node.text), node.filters);
                    break;
                case NodeKind::value:
                    append(node.value->text, node.filters);
                    break;
                case NodeKind::field:
                    append(current_item(node.value).find(node.text)->second, node.filters);
                    break;
                case NodeKind::open:
                    if (!is_true(*node.value)) {
                        i = node.partner;
                    } else if (node.value->kind == Values::Kind::list) {
                        lists_.push_back({node.value, 0});
                    }
                    break;
                case NodeKind::open_inverted:
                    if (is_true(*node.value)) {
                        i = node.partner;
                    }
                    break;
                case NodeKind::close:
                    if (repeat(nodes_[node.partner])) {
                        i = node.partner;
                    }
                    break;
            }
        }
        return std::move(result_);
    }

private:
    struct OpenList {
        const Values::Value* list;
        std::size_t item;
    };

    static bool is_true(const Values::Value& value) {
        switch (value.kind) {
            case Values::Kind::condition:
                return value.is_true;
            case Values::Kind::list:
                return !value.items.empty();
            default:
                return !value.text.empty();
        }
    }

    const Values::Item& current_item(const Values::Value* list) const {
        const auto open = std::find_if(lists_.begin(), lists_.end(),
                                       [&](const OpenList& candidate) { return candidate.list == list; });
        return list->items[open->item];
    }

    // At the end of a section: true if a list has another item.
    bool repeat(const TemplateNode& opening) {
        if (opening.kind != NodeKind::open || opening.value->kind != Values::Kind::list) {
            return false;
        }
        if (++lists_.back().item < opening.value->items.size()) {
            return true;
        }
        lists_.pop_back();
        return false;
    }

    void append(std::string text, const std::vector<Filter>& filters) {
        check_size(text);
        for (const Filter filter : filters) {
            text = filter(text);
            check_size(text);  // each filter can double the text
        }
        result_ += text;
    }

    void check_size(const std::string& text) const {
        if (text.size() > max_file_size - result_.size()) {
            throw Failure(printable(file_) + ": the result is larger than " + std::to_string(max_file_size) +
                          " bytes");
        }
    }

    const std::vector<TemplateNode>& nodes_;
    std::string_view file_;
    std::vector<OpenList> lists_;
    std::string result_;
};

std::string expand_template(std::string_view source, std::string_view file, const Values& values) {
    const std::vector<TemplateNode> nodes = TemplateReader(source, file, values).read();
    return TemplateWriter(nodes, file).write();
}

}  // namespace cgen
