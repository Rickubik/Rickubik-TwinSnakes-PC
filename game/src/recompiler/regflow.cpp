#include "regflow.h"

#include <cctype>
#include <string_view>
#include <unordered_map>

namespace regflow {

int bank(char letter) {
    switch (letter) {
    case 'r': return 0;
    case 'f': return 1;
    case 'p': return 2;
    default: return -1;
    }
}

namespace {

// One step of the function: a statement, or a mark
struct Step {
    enum Kind : uint8_t { Plain, WriteBack, ReadBack } kind = Plain;
    bool falls = true;         // goes on to the step after it
    Regs reads;                // before the assignments
    Regs sets;                 // may assign
    Regs always;               // assigns whatever happens inside it
    std::vector<int> jumps;    // other steps it can go to
};

bool wordChar(char c) { return isalnum(static_cast<unsigned char>(c)) || c == '_'; }

class Reader {
public:
    explicit Reader(std::string_view text) : s_(text) {}

    bool run() {
        while (ok_) {
            blanks();
            if (at_ >= s_.size()) break;
            statement();
        }
        if (!ok_) return false;
        // the end of the text: a return
        open(Step{});
        steps_.back().falls = false;
        for (const auto& [step, label] : waiting_) {
            const auto it = labels_.find(label);
            if (it == labels_.end()) return false;
            steps_[size_t(step)].jumps.push_back(it->second);
        }
        return true;
    }

    int labelled(const std::string& name) const {
        const auto it = labels_.find(name);
        return it == labels_.end() ? int(steps_.size()) : it->second;
    }

    std::vector<Step> steps_;
    std::vector<int> marks_;

private:
    int open(Step step) {
        steps_.push_back(std::move(step));
        return int(steps_.size()) - 1;
    }

    void blanks() {
        while (at_ < s_.size()) {
            if (isspace(static_cast<unsigned char>(s_[at_]))) {
                at_++;
            } else if (s_.compare(at_, 2, "//") == 0) {
                const size_t end = s_.find('\n', at_);
                at_ = end == std::string_view::npos ? s_.size() : end + 1;
            } else {
                return;
            }
        }
    }

    bool take(std::string_view what) {
        blanks();
        if (s_.compare(at_, what.size(), what) != 0) return false;
        if (wordChar(what.back()) && at_ + what.size() < s_.size() && wordChar(s_[at_ + what.size()])) return false;
        at_ += what.size();
        return true;
    }

    // the text of a parenthesis that opens here
    std::string_view parenthesis() {
        blanks();
        if (at_ >= s_.size() || s_[at_] != '(') {
            ok_ = false;
            return {};
        }
        const size_t from = at_;
        int depth = 0;
        for (; at_ < s_.size(); at_++) {
            if (s_[at_] == '(') depth++;
            if (s_[at_] == ')' && --depth == 0) {
                at_++;
                return s_.substr(from, at_ - from);
            }
        }
        ok_ = false;
        return {};
    }

    // A statement without its own flow: what it reads, and what it assigns ("rN = "). An assignment
    // inside parentheses or behind a condition may not happen.
    static void expression(std::string_view e, Step& step) {
        const bool conditional = e.find('?') != e.npos || e.find("&&") != e.npos || e.find("||") != e.npos;
        int depth = 0;
        for (size_t i = 0; i < e.size();) {
            const char ch = e[i];
            if (ch == '(') depth++;
            if (ch == ')') depth--;
            const int b = bank(ch);
            const bool starts = b >= 0 && (i == 0 || !(wordChar(e[i - 1]) || e[i - 1] == '.'));
            if (!starts || i + 1 >= e.size() || !isdigit(static_cast<unsigned char>(e[i + 1]))) {
                i++;
                continue;
            }
            size_t j = i + 1;
            uint32_t n = 0;
            while (j < e.size() && isdigit(static_cast<unsigned char>(e[j]))) n = n * 10 + uint32_t(e[j++] - '0');
            if (n < 32 && (j >= e.size() || !wordChar(e[j]))) {
                if (e.compare(j, 3, " = ") == 0) {
                    step.sets.add(b, n);
                    if (depth == 0 && !conditional) step.always.add(b, n);
                } else {
                    step.reads.add(b, n);
                }
            }
            i = j;
        }
    }

    void plain(std::string_view text) {
        Step step;
        expression(text, step);
        open(std::move(step));
    }

    void statement() {
        blanks();
        if (at_ >= s_.size()) {
            ok_ = false;
            return;
        }
        if (s_[at_] == '@') {
            const bool back = s_.compare(at_, 3, "@F@") == 0;
            if (!back && s_.compare(at_, 3, "@R@") != 0) {
                ok_ = false;
                return;
            }
            at_ += 3;
            Step step;
            step.kind = back ? Step::WriteBack : Step::ReadBack;
            marks_.push_back(open(std::move(step)));
            return;
        }
        if (take("{")) {
            while (ok_ && !take("}")) {
                if (at_ >= s_.size()) ok_ = false;
                else statement();
            }
            return;
        }
        if (take("if")) {
            plain(parenthesis());
            if (!ok_) return;
            const int test = int(steps_.size()) - 1;
            if (!take("[[unlikely]]")) take("[[likely]]");
            statement();
            if (!ok_) return;
            if (!take("else")) {
                // (the step that comes next, whatever it is)
                steps_[size_t(test)].jumps.push_back(int(steps_.size()));
                return;
            }
            const int end = open(Step{});  // the first branch leaves over the second one
            steps_[size_t(end)].falls = false;
            steps_[size_t(test)].jumps.push_back(int(steps_.size()));
            statement();
            steps_[size_t(end)].jumps.push_back(int(steps_.size()));
            return;
        }
        if (take("switch")) {
            plain(parenthesis());
            if (!ok_ || !take("{")) {
                ok_ = false;
                return;
            }
            const int head = int(steps_.size()) - 1;
            while (ok_ && !take("}")) {
                blanks();
                if (at_ >= s_.size()) {
                    ok_ = false;
                } else if (take("case") || take("default")) {
                    const size_t colon = s_.find(':', at_);
                    if (colon == std::string_view::npos) {
                        ok_ = false;
                        return;
                    }
                    at_ = colon + 1;
                    steps_[size_t(head)].jumps.push_back(int(steps_.size()));
                } else {
                    statement();
                }
            }
            // (no case taken: on to what follows, as the head falls through to it)
            steps_[size_t(head)].jumps.push_back(int(steps_.size()));
            return;
        }
        if (take("goto")) {
            blanks();
            const size_t end = s_.find(';', at_);
            if (end == std::string_view::npos) {
                ok_ = false;
                return;
            }
            Step step;
            step.falls = false;
            waiting_.push_back({open(std::move(step)), std::string(s_.substr(at_, end - at_))});
            at_ = end + 1;
            return;
        }
        if (take("return")) {
            const size_t end = s_.find(';', at_);
            if (end == std::string_view::npos) {
                ok_ = false;
                return;
            }
            plain(s_.substr(at_, end - at_));
            steps_.back().falls = false;
            at_ = end + 1;
            return;
        }
        for (const char* word : {"for", "while", "do", "break", "continue", "else", "case", "default", "try"})
            if (take(word)) {
                ok_ = false;
                return;
            }
        // a label, or a statement up to its semicolon
        size_t end = at_;
        while (end < s_.size() && wordChar(s_[end])) end++;
        if (end > at_ && end < s_.size() && s_[end] == ':' && (end + 1 >= s_.size() || s_[end + 1] != ':')) {
            labels_[std::string(s_.substr(at_, end - at_))] = int(steps_.size());
            at_ = end + 1;
            return;
        }
        int depth = 0;
        for (end = at_; end < s_.size(); end++) {
            const char ch = s_[end];
            if (ch == '(' || ch == '[' || ch == '{') depth++;
            if (ch == ')' || ch == ']' || ch == '}') depth--;
            if (depth < 0 || ch == '@') break;
            if (ch == ';' && depth == 0) {
                plain(s_.substr(at_, end - at_));
                at_ = end + 1;
                return;
            }
        }
        ok_ = false;
    }

    std::string_view s_;
    size_t at_ = 0;
    bool ok_ = true;
    std::unordered_map<std::string, int> labels_;
    std::vector<std::pair<int, std::string>> waiting_;
};

}  // namespace

bool plan(const std::string& body, const std::string& start, Plan& out) {
    Reader reader(body);
    if (!reader.run()) return false;
    const size_t first = size_t(start.empty() ? 0 : reader.labelled(start));
    if (first >= reader.steps_.size()) return false;
    const auto& steps = reader.steps_;
    const size_t count = steps.size();
    const auto eachNext = [&](size_t i, auto&& visit) {
        if (steps[i].falls && i + 1 < count) visit(i + 1);
        for (const int to : steps[i].jumps)
            if (size_t(to) < count) visit(size_t(to));
    };

    // r1 goes to the Ctx with every assignment: it is never out of date there
    Regs stackPointer;
    stackPointer.add(0, 1);

    // changed: forwards, what may differ from the Ctx before each step
    std::vector<Regs> changed(count);
    std::vector<char> seen(count, 0);
    std::vector<size_t> work{first};
    seen[first] = 1;
    while (!work.empty()) {
        const size_t i = work.back();
        work.pop_back();
        Regs after;
        if (steps[i].kind == Step::Plain) {
            after = changed[i];
            after.merge(steps[i].sets.without(stackPointer));
        }
        eachNext(i, [&](size_t to) {
            if (changed[to].merge(after) || !seen[to]) {
                seen[to] = 1;
                work.push_back(to);
            }
        });
    }

    // needed: backwards, what is read before it is assigned
    std::vector<std::vector<size_t>> before(count);
    for (size_t i = 0; i < count; i++) eachNext(i, [&](size_t to) { before[to].push_back(i); });
    std::vector<Regs> needed(count), neededAfter(count);
    work.clear();
    for (size_t i = 0; i < count; i++) work.push_back(i);
    while (!work.empty()) {
        const size_t i = work.back();
        work.pop_back();
        Regs after;
        eachNext(i, [&](size_t to) { after.merge(needed[to]); });
        neededAfter[i] = after;
        Regs now;
        switch (steps[i].kind) {
        case Step::Plain:
            now = after.without(steps[i].always);
            now.merge(steps[i].reads);
            break;
        case Step::WriteBack:
            now = after;
            now.merge(changed[i]);
            break;
        case Step::ReadBack: break;  // (everything needed after it comes from the Ctx)
        }
        if (needed[i].merge(now))
            for (const size_t from : before[i]) work.push_back(from);
    }

    out.entry = needed[first];
    out.marks.clear();
    for (const int mark : reader.marks_)
        out.marks.push_back(steps[size_t(mark)].kind == Step::WriteBack ? changed[size_t(mark)]
                                                                        : neededAfter[size_t(mark)]);
    return true;
}

}  // namespace regflow
