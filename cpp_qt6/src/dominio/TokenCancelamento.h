// Cooperative thread-safe cancellation token shared across engines, converters and exporters.
#pragma once

#include <atomic>
#include <functional>
#include <memory>

namespace mdb2sql {

    class TokenCancelamento {
    public:
        TokenCancelamento() = default;

        [[nodiscard]] static TokenCancelamento criar() {
            return TokenCancelamento(std::make_shared<std::atomic<bool>>(false));
        }

        [[nodiscard]] static TokenCancelamento nunca() {
            return TokenCancelamento();
        }

        void cancelar() const noexcept {
            if (flag_) {
                flag_->store(true, std::memory_order_release);
            }
        }

        [[nodiscard]] bool cancelado() const noexcept {
            return flag_ && flag_->load(std::memory_order_acquire);
        }

        [[nodiscard]] explicit operator bool() const noexcept {
            return static_cast<bool>(flag_);
        }

        [[nodiscard]] std::function<bool()> comoCallback() const {
            const auto flag = flag_;
            if (!flag) {
                return {};
            }
            return [flag]() { return flag->load(std::memory_order_acquire); };
        }

    private:
        explicit TokenCancelamento(std::shared_ptr<std::atomic<bool>> flag)
            : flag_(std::move(flag)) {}

        std::shared_ptr<std::atomic<bool>> flag_;
    };

} // namespace mdb2sql
