#include "word_list.h"

#include "unicode.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include <fcntl.h>
#include <unistd.h>

namespace hangman {
namespace {

bool isBlank(char c) {
    return c == ' ' || c == '\t';
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && isBlank(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isBlank(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

bool equalFolded(std::string_view a, std::string_view b) {
    const auto left = decodeUtf8(a);
    const auto right = decodeUtf8(b);
    return left && right && foldCase(*left) == foldCase(*right);
}

struct BadLine {
    std::string reason;
};

// Splits a line into its fields. Only the first `columns` commas separate fields; an unquoted last field keeps its
// commas if `restIsText` is set, which is how a hint may contain commas without quotation marks.
class FieldReader {
public:
    explicit FieldReader(std::string_view line) : rest_(line) {}

    bool atEnd() const { return !more_; }

    std::string next(bool restIsText) {
        while (!rest_.empty() && isBlank(rest_.front())) {
            rest_.remove_prefix(1);
        }
        return !rest_.empty() && rest_.front() == '"' ? quoted() : plain(restIsText);
    }

private:
    std::string plain(bool restIsText) {
        const std::size_t comma = restIsText ? std::string_view::npos : rest_.find(',');
        const std::string_view field = rest_.substr(0, comma);
        advancePast(comma);
        return std::string(trimmed(field));
    }

    std::string quoted() {
        std::string field;
        std::size_t i = 1;
        while (true) {
            const std::size_t mark = rest_.find('"', i);
            if (mark == std::string_view::npos) {
                throw BadLine{"a quotation mark is not closed"};
            }
            field += rest_.substr(i, mark - i);
            if (mark + 1 < rest_.size() && rest_[mark + 1] == '"') {
                field += '"';
                i = mark + 2;
                continue;
            }
            i = mark + 1;
            break;
        }
        while (i < rest_.size() && isBlank(rest_[i])) {
            ++i;
        }
        if (i < rest_.size() && rest_[i] != ',') {
            throw BadLine{"there is text behind a closing quotation mark"};
        }
        advancePast(i < rest_.size() ? i : std::string_view::npos);
        return std::string(trimmed(field));
    }

    void advancePast(std::size_t comma) {
        more_ = comma != std::string_view::npos;
        rest_ = more_ ? rest_.substr(comma + 1) : std::string_view();
    }

    std::string_view rest_;
    bool more_ = true;
};

// Checks the characters of a field and brings accents into their joined form.
std::u32string checkedText(const std::string& field, const char* what, std::size_t longest) {
    const auto decoded = decodeUtf8(field);
    if (!decoded) {
        throw BadLine{"the line is not valid UTF-8"};
    }
    std::u32string kept;
    for (char32_t c : *decoded) {
        if (isControl(c)) {
            throw BadLine{std::string("the ") + what + " contains a control character"};
        }
        if (!isIgnorable(c)) {
            kept += c;
        }
    }
    std::u32string text = composeAccents(kept);
    if (text.size() > longest) {
        throw BadLine{std::string("the ") + what + " has more than " + std::to_string(longest) + " characters"};
    }
    return text;
}

class ListBuilder {
public:
    explicit ListBuilder(std::string name) { list_.name = std::move(name); }

    // Returns false when nothing more can be taken.
    bool line(std::string_view text) {
        ++lineNumber_;
        if (lineNumber_ == 1 && text.substr(0, 3) == "\xEF\xBB\xBF") {
            text.remove_prefix(3);
        }
        if (!text.empty() && text.back() == '\r') {
            text.remove_suffix(1);
        }
        text = trimmed(text);
        if (text.empty() || text.front() == '#') {
            return true;
        }
        const bool first = !sawContent_;
        sawContent_ = true;
        if (first && isHeading(text)) {
            return true;
        }
        if (accepted_ == limits::kEntries) {
            fault("there are more than " + std::to_string(limits::kEntries) + " entries, the rest is ignored");
            return false;
        }
        try {
            entry(text);
            ++accepted_;
        } catch (const BadLine& bad) {
            fault(bad.reason);
        }
        return true;
    }

    void tooLongLine() {
        ++lineNumber_;
        sawContent_ = true;
        fault("the line is longer than " + std::to_string(limits::kLineBytes / 1024) + " KB");
    }

    void tooLongFile() {
        ++lineNumber_;
        fault("the list is larger than " + std::to_string(limits::kFileBytes / (1024 * 1024)) +
              " MB, the rest is ignored");
    }

    WordList take() { return std::move(list_); }

private:
    void fault(std::string reason) {
        ++list_.faultCount;
        if (list_.faults.size() < limits::kReportedFaults) {
            list_.faults.push_back({lineNumber_, std::move(reason)});
        }
    }

    bool isHeading(std::string_view text) {
        std::vector<std::string> fields;
        try {
            for (FieldReader reader(text); !reader.atEnd();) {
                fields.push_back(reader.next(false));
            }
        } catch (const BadLine&) {
            return false;
        }
        if (fields.size() < 2 || !equalFolded(fields[0], "word") || !equalFolded(fields[1], "hint")) {
            return false;
        }
        if (!decodeUtf8(text)) {
            return false; // reported like every other damaged line
        }
        hasSubjects_ = fields.size() >= 3 && equalFolded(fields[2], "category");
        return true;
    }

    void entry(std::string_view text) {
        FieldReader reader(text);
        const std::u32string word = checkedText(reader.next(false), "word", limits::kWordCharacters);
        std::u32string hint;
        std::u32string subject;
        if (!reader.atEnd()) {
            hint = checkedText(reader.next(!hasSubjects_), "hint", limits::kHintCharacters);
        }
        if (hasSubjects_ && !reader.atEnd()) {
            subject = checkedText(reader.next(false), "category", limits::kSubjectCharacters);
        }
        if (!reader.atEnd()) {
            throw BadLine{"there are too many fields; a hint with a comma needs quotation marks here"};
        }
        int letters = 0;
        for (const Cell& cell : splitCells(word)) {
            letters += cell.letter != 0 ? 1 : 0;
        }
        if (letters == 0) {
            throw BadLine{"the word has no letter that can be guessed"};
        }

        const auto [position, isNew] = known_.emplace(encodeUtf8(foldCase(word)), list_.entries.size());
        if (isNew) {
            Entry fresh;
            fresh.word = encodeUtf8(word);
            fresh.letters = letters;
            list_.entries.push_back(std::move(fresh));
        } else {
            ++list_.merged;
        }
        Entry& target = list_.entries[position->second];
        const std::string place = std::to_string(position->second);
        if (!hint.empty() && seen_.insert(place + "h" + encodeUtf8(hint)).second) {
            target.hints.push_back(encodeUtf8(hint));
        }
        if (!subject.empty() && seen_.insert(place + "s" + encodeUtf8(foldCase(subject))).second) {
            target.subjects.push_back(encodeUtf8(subject));
        }
    }

    WordList list_;
    std::unordered_map<std::string, std::size_t> known_; // folded word to its place in the list
    // The hints and categories of all words, each behind the place of its word. One word can have 100000 of them, so
    // going through the ones it already has would take minutes.
    std::unordered_set<std::string> seen_;
    std::size_t lineNumber_ = 0;
    std::size_t accepted_ = 0;
    bool sawContent_ = false;
    bool hasSubjects_ = false;
};

class FileDescriptor {
public:
    explicit FileDescriptor(int fd, bool owned) : fd_(fd), owned_(owned) {}
    ~FileDescriptor() {
        if (owned_ && fd_ >= 0) {
            close(fd_);
        }
    }
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    int get() const { return fd_; }

private:
    int fd_;
    bool owned_;
};

} // namespace

std::vector<std::pair<std::string, std::size_t>> WordList::subjects() const {
    std::vector<std::pair<std::string, std::size_t>> result;
    std::unordered_map<std::string, std::size_t> place;
    for (const Entry& entry : entries) {
        for (const std::string& subject : entry.subjects) {
            const std::string key = encodeUtf8(foldCase(decodeUtf8(subject).value_or(U"")));
            const auto [position, isNew] = place.emplace(key, result.size());
            if (isNew) {
                result.emplace_back(subject, 0);
            }
            ++result[position->second].second;
        }
    }
    return result;
}

std::vector<std::string> WordList::faultMessages() const {
    std::vector<std::string> messages;
    const std::string shownName = printable(name);
    for (const Fault& fault : faults) {
        messages.push_back(shownName + ":" + std::to_string(fault.line) + ": " + fault.reason);
    }
    if (faultCount > faults.size()) {
        messages.push_back(shownName + ": " + std::to_string(faultCount - faults.size()) + " more faulty lines");
    }
    return messages;
}

WordList readWordList(const ByteSource& source, std::string name) {
    ListBuilder builder(std::move(name));
    std::vector<char> buffer(limits::kLineBytes);
    std::string line;
    bool skipping = false; // inside a line that is too long
    std::size_t total = 0;
    while (true) {
        // One byte more than allowed is asked for, so that a list of exactly the greatest size is still complete.
        const std::size_t wanted = std::min(buffer.size(), limits::kFileBytes + 1 - total);
        const std::size_t count = source(buffer.data(), wanted);
        if (count == 0) {
            break;
        }
        total += count;
        const bool isTooLong = total > limits::kFileBytes;
        std::string_view piece(buffer.data(), isTooLong ? count - 1 : count);
        while (!piece.empty()) {
            const std::size_t end = piece.find('\n');
            const std::string_view part = piece.substr(0, end);
            if (!skipping && line.size() + part.size() > limits::kLineBytes) {
                skipping = true;
                line.clear();
                builder.tooLongLine();
            }
            if (!skipping) {
                line += part;
            }
            if (end == std::string_view::npos) {
                break;
            }
            if (!skipping && !builder.line(line)) {
                return builder.take();
            }
            skipping = false;
            line.clear();
            piece.remove_prefix(end + 1);
        }
        if (isTooLong) {
            builder.tooLongFile();
            return builder.take();
        }
    }
    if (!line.empty()) {
        builder.line(line);
    }
    return builder.take();
}

WordList parseWordList(std::string_view text, std::string name) {
    const ByteSource source = [&text](char* buffer, std::size_t size) {
        const std::size_t count = text.copy(buffer, size);
        text.remove_prefix(count);
        return count;
    };
    return readWordList(source, std::move(name));
}

WordList loadWordList(const std::string& path) {
    const bool standardInput = path == "-";
    const std::string name = standardInput ? "standard input" : path;
    const FileDescriptor file(standardInput ? STDIN_FILENO : open(path.c_str(), O_RDONLY | O_CLOEXEC),
                              !standardInput);
    if (file.get() < 0) {
        throw UnreadableList(printable(name) + ": " + std::strerror(errno));
    }
    const ByteSource source = [&](char* buffer, std::size_t size) {
        while (true) {
            const ssize_t count = read(file.get(), buffer, size);
            if (count >= 0) {
                return static_cast<std::size_t>(count);
            }
            if (errno != EINTR) {
                throw UnreadableList(printable(name) + ": " + std::strerror(errno));
            }
        }
    };
    return readWordList(source, name);
}

WordList builtInWordList() {
    return parseWordList(builtInWordListText(), "built-in list");
}

bool hasSubject(const WordList& list, const std::string& subject) {
    return std::any_of(list.entries.begin(), list.entries.end(), [&](const Entry& entry) {
        return std::any_of(entry.subjects.begin(), entry.subjects.end(),
                           [&](const std::string& other) { return equalFolded(other, subject); });
    });
}

std::vector<Entry> selectEntries(const WordList& list, const Selection& selection) {
    std::vector<Entry> chosen;
    for (const Entry& entry : list.entries) {
        if (entry.letters < selection.shortest || entry.letters > selection.longest) {
            continue;
        }
        const bool fits = selection.subject.empty() ||
                          std::any_of(entry.subjects.begin(), entry.subjects.end(), [&](const std::string& subject) {
                              return equalFolded(subject, selection.subject);
                          });
        if (fits) {
            chosen.push_back(entry);
        }
    }
    return chosen;
}

} // namespace hangman
