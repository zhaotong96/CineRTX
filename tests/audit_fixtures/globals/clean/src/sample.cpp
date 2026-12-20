// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
constexpr int kAnswer = 42;

int add(int a, int b) {
    const int sum = a + b;
    return sum + kAnswer;
}
