#pragma once

#include <string>

// Типы токенов
enum class TokenType {
    Identifier,      // Идентификатор
    IntLiteral,      // Целое число int
    LongLiteral,     // Целое число long
    BooleanLiteral,  // Логическое значение
    StringLiteral,   // Строка
    CharLiteral,     // Символ
    Keyword,         // Ключевое слово
    Symbol,          // Оператор или разделитель
    Invalid,         // Ошибочный токен
    EndOfFile        // Конец файла
};

// Информация об одном токене
struct Token {
    TokenType type;        // Тип токена
    std::string lexeme;    // Исходный текст, включая кавычки и экранирование
    int line;              // Номер строки
    int column;            // Номер столбца
};
