#pragma once

#include <functional>
#include <streambuf>
#include <string>
#include <utility>

namespace portformance::testing {

// Input that runs an action at the moment the program asks its first question,
// then answers with `text`. This is how tests change the world while the user
// is deciding.
class ActionInput : public std::streambuf {
public:
    ActionInput(std::function<void()> action, std::string text)
        : action_(std::move(action)), text_(std::move(text)) {}

protected:
    int_type underflow() override {
        if (done_ || text_.empty()) return traits_type::eof();
        done_ = true;
        action_();
        setg(text_.data(), text_.data(), text_.data() + text_.size());
        return traits_type::to_int_type(text_[0]);
    }

private:
    std::function<void()> action_;
    std::string text_;
    bool done_ = false;
};

}  // namespace portformance::testing
