/*
 *  emojisymbols.h - symbols that are not emoji, for emojipicker.c: arrows, math, Greek,
 *  currencies, typography, box drawing... with English and Russian names to search by.
 *  Data only; drawn by whatever installed font has them, like the emoji.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#ifndef _EMOJISYMBOLS_H
#define _EMOJISYMBOLS_H

typedef struct {
	gunichar c;
	const gchar *en, *ru;
} Symbol;

static const Symbol sym_arrows[] = {
	{ 0x2190, "left arrow", "стрелка влево" }, { 0x2192, "right arrow", "стрелка вправо" },
	{ 0x2191, "up arrow", "стрелка вверх" }, { 0x2193, "down arrow", "стрелка вниз" },
	{ 0x2194, "left right arrow", "стрелка влево вправо" }, { 0x2195, "up down arrow", "стрелка вверх вниз" },
	{ 0x2196, "up left arrow", "стрелка вверх влево" }, { 0x2197, "up right arrow", "стрелка вверх вправо" },
	{ 0x2198, "down right arrow", "стрелка вниз вправо" }, { 0x2199, "down left arrow", "стрелка вниз влево" },
	{ 0x21D0, "double left arrow", "двойная стрелка влево" }, { 0x21D2, "double right arrow implies", "двойная стрелка вправо следует" },
	{ 0x21D1, "double up arrow", "двойная стрелка вверх" }, { 0x21D3, "double down arrow", "двойная стрелка вниз" },
	{ 0x21D4, "double left right arrow iff", "двойная стрелка влево вправо равносильно" },
	{ 0x21D5, "double up down arrow", "двойная стрелка вверх вниз" },
	{ 0x27F5, "long left arrow", "длинная стрелка влево" }, { 0x27F6, "long right arrow", "длинная стрелка вправо" },
	{ 0x27F7, "long left right arrow", "длинная стрелка влево вправо" },
	{ 0x21A9, "left arrow with hook return", "стрелка влево с крючком возврат" },
	{ 0x21AA, "right arrow with hook", "стрелка вправо с крючком" },
	{ 0x21B5, "down left arrow enter return", "стрелка вниз влево ввод" },
	{ 0x21BA, "anticlockwise arrow", "стрелка против часовой" }, { 0x21BB, "clockwise arrow", "стрелка по часовой" },
	{ 0x21C4, "right over left arrows", "стрелки вправо и влево" }, { 0x21C5, "up down arrows", "стрелки вверх и вниз" },
	{ 0x2794, "heavy right arrow", "жирная стрелка вправо" }, { 0x279C, "round right arrow", "округлая стрелка вправо" },
	{ 0x27A4, "arrowhead right", "наконечник стрелки вправо" },
	{ 0x2B05, "black left arrow", "чёрная стрелка влево" }, { 0x27A1, "black right arrow", "чёрная стрелка вправо" },
	{ 0x2B06, "black up arrow", "чёрная стрелка вверх" }, { 0x2B07, "black down arrow", "чёрная стрелка вниз" },
	{ 0x25C0, "left triangle", "треугольник влево" }, { 0x25B6, "right triangle play", "треугольник вправо" },
	{ 0 }
};

static const Symbol sym_math[] = {
	{ 0x00B1, "plus minus", "плюс минус" }, { 0x2213, "minus plus", "минус плюс" },
	{ 0x00D7, "multiplication times", "умножение умножить" }, { 0x00F7, "division divide", "деление разделить" },
	{ 0x2212, "minus", "минус" }, { 0x22C5, "dot operator", "точка умножение" },
	{ 0x2248, "almost equal approximately", "примерно равно" }, { 0x2260, "not equal", "не равно" },
	{ 0x2261, "identical", "тождественно" }, { 0x2264, "less or equal", "меньше или равно" },
	{ 0x2265, "greater or equal", "больше или равно" }, { 0x226A, "much less", "много меньше" },
	{ 0x226B, "much greater", "много больше" }, { 0x221E, "infinity", "бесконечность" },
	{ 0x221A, "square root", "квадратный корень" }, { 0x221B, "cube root", "кубический корень" },
	{ 0x2211, "sum sigma", "сумма сигма" }, { 0x220F, "product", "произведение" },
	{ 0x222B, "integral", "интеграл" }, { 0x222E, "contour integral", "контурный интеграл" },
	{ 0x2202, "partial differential", "частная производная" }, { 0x2206, "increment delta", "приращение дельта" },
	{ 0x2207, "nabla", "набла" }, { 0x2208, "element of", "принадлежит" },
	{ 0x2209, "not element of", "не принадлежит" }, { 0x2282, "subset", "подмножество" },
	{ 0x2283, "superset", "надмножество" }, { 0x2286, "subset or equal", "подмножество или равно" },
	{ 0x2287, "superset or equal", "надмножество или равно" }, { 0x222A, "union", "объединение" },
	{ 0x2229, "intersection", "пересечение" }, { 0x2205, "empty set", "пустое множество" },
	{ 0x2200, "for all", "для всех квантор" }, { 0x2203, "there exists", "существует квантор" },
	{ 0x00AC, "not negation", "не отрицание" }, { 0x2227, "and conjunction", "и конъюнкция" },
	{ 0x2228, "or disjunction", "или дизъюнкция" }, { 0x2295, "circled plus xor", "плюс в круге исключающее или" },
	{ 0x2297, "circled times", "умножение в круге" }, { 0x221D, "proportional", "пропорционально" },
	{ 0x2220, "angle", "угол" }, { 0x22A5, "perpendicular", "перпендикулярно" },
	{ 0x2225, "parallel", "параллельно" }, { 0x2234, "therefore", "следовательно" },
	{ 0x2235, "because", "так как" }, { 0x00B0, "degree", "градус" },
	{ 0x2032, "prime minute", "штрих минута" }, { 0x2033, "double prime second", "двойной штрих секунда" },
	{ 0x2030, "per mille", "промилле" }, { 0x2115, "natural numbers", "натуральные числа" },
	{ 0x2124, "integers", "целые числа" }, { 0x211A, "rational numbers", "рациональные числа" },
	{ 0x211D, "real numbers", "вещественные числа" }, { 0x2102, "complex numbers", "комплексные числа" },
	{ 0 }
};

static const Symbol sym_numbers[] = {
	{ 0x00BD, "one half", "одна вторая половина" }, { 0x2153, "one third", "одна треть" },
	{ 0x2154, "two thirds", "две трети" }, { 0x00BC, "one quarter", "одна четверть" },
	{ 0x00BE, "three quarters", "три четверти" }, { 0x2155, "one fifth", "одна пятая" },
	{ 0x2159, "one sixth", "одна шестая" }, { 0x215B, "one eighth", "одна восьмая" },
	{ 0x2070, "superscript zero", "верхний индекс ноль" }, { 0x00B9, "superscript one", "верхний индекс один" },
	{ 0x00B2, "superscript two squared", "верхний индекс два квадрат" },
	{ 0x00B3, "superscript three cubed", "верхний индекс три куб" },
	{ 0x2074, "superscript four", "верхний индекс четыре" }, { 0x2075, "superscript five", "верхний индекс пять" },
	{ 0x2076, "superscript six", "верхний индекс шесть" }, { 0x2077, "superscript seven", "верхний индекс семь" },
	{ 0x2078, "superscript eight", "верхний индекс восемь" }, { 0x2079, "superscript nine", "верхний индекс девять" },
	{ 0x207A, "superscript plus", "верхний индекс плюс" }, { 0x207B, "superscript minus", "верхний индекс минус" },
	{ 0x207F, "superscript n", "верхний индекс n" },
	{ 0x2080, "subscript zero", "нижний индекс ноль" }, { 0x2081, "subscript one", "нижний индекс один" },
	{ 0x2082, "subscript two", "нижний индекс два" }, { 0x2083, "subscript three", "нижний индекс три" },
	{ 0x2084, "subscript four", "нижний индекс четыре" }, { 0x2085, "subscript five", "нижний индекс пять" },
	{ 0x2086, "subscript six", "нижний индекс шесть" }, { 0x2087, "subscript seven", "нижний индекс семь" },
	{ 0x2088, "subscript eight", "нижний индекс восемь" }, { 0x2089, "subscript nine", "нижний индекс девять" },
	{ 0x2160, "roman numeral one", "римская цифра один" }, { 0x2161, "roman numeral two", "римская цифра два" },
	{ 0x2162, "roman numeral three", "римская цифра три" }, { 0x2163, "roman numeral four", "римская цифра четыре" },
	{ 0x2164, "roman numeral five", "римская цифра пять" }, { 0x2169, "roman numeral ten", "римская цифра десять" },
	{ 0x2460, "circled one", "один в круге" }, { 0x2461, "circled two", "два в круге" },
	{ 0x2462, "circled three", "три в круге" }, { 0x2463, "circled four", "четыре в круге" },
	{ 0x2464, "circled five", "пять в круге" },
	{ 0 }
};

static const Symbol sym_greek[] = {
	{ 0x03B1, "alpha", "альфа" }, { 0x03B2, "beta", "бета" }, { 0x03B3, "gamma", "гамма" },
	{ 0x03B4, "delta", "дельта" }, { 0x03B5, "epsilon", "эпсилон" }, { 0x03B6, "zeta", "дзета" },
	{ 0x03B7, "eta", "эта" }, { 0x03B8, "theta", "тета" }, { 0x03B9, "iota", "йота" },
	{ 0x03BA, "kappa", "каппа" }, { 0x03BB, "lambda", "лямбда" }, { 0x03BC, "mu micro", "мю микро" },
	{ 0x03BD, "nu", "ню" }, { 0x03BE, "xi", "кси" }, { 0x03BF, "omicron", "омикрон" },
	{ 0x03C0, "pi", "пи" }, { 0x03C1, "rho", "ро" }, { 0x03C3, "sigma", "сигма" },
	{ 0x03C2, "final sigma", "конечная сигма" }, { 0x03C4, "tau", "тау" }, { 0x03C5, "upsilon", "ипсилон" },
	{ 0x03C6, "phi", "фи" }, { 0x03C7, "chi", "хи" }, { 0x03C8, "psi", "пси" }, { 0x03C9, "omega", "омега" },
	{ 0x0393, "capital gamma", "заглавная гамма" }, { 0x0394, "capital delta", "заглавная дельта" },
	{ 0x0398, "capital theta", "заглавная тета" }, { 0x039B, "capital lambda", "заглавная лямбда" },
	{ 0x039E, "capital xi", "заглавная кси" }, { 0x03A0, "capital pi", "заглавная пи" },
	{ 0x03A3, "capital sigma", "заглавная сигма" }, { 0x03A6, "capital phi", "заглавная фи" },
	{ 0x03A8, "capital psi", "заглавная пси" }, { 0x03A9, "capital omega ohm", "заглавная омега ом" },
	{ 0 }
};

static const Symbol sym_currency[] = {
	{ 0x20AC, "euro", "евро" }, { 0x0024, "dollar", "доллар" }, { 0x00A3, "pound sterling", "фунт стерлингов" },
	{ 0x00A5, "yen yuan", "иена юань" }, { 0x20BD, "ruble rouble", "рубль" }, { 0x20B4, "hryvnia", "гривна" },
	{ 0x20B8, "tenge", "тенге" }, { 0x20BF, "bitcoin", "биткоин" }, { 0x00A2, "cent", "цент" },
	{ 0x20B9, "rupee", "рупия" }, { 0x20A9, "won", "вона" }, { 0x20AA, "shekel", "шекель" },
	{ 0x20BA, "lira", "лира" }, { 0x20AB, "dong", "донг" }, { 0x20B1, "peso", "песо" },
	{ 0x20BC, "manat", "манат" }, { 0x20BE, "lari", "лари" }, { 0x0192, "florin", "флорин" },
	{ 0x00A4, "currency sign", "знак валюты" },
	{ 0 }
};

static const Symbol sym_typography[] = {
	{ 0x00AB, "left guillemet quote", "кавычка ёлочка левая" }, { 0x00BB, "right guillemet quote", "кавычка ёлочка правая" },
	{ 0x201E, "low double quote", "кавычка лапка нижняя" }, { 0x201C, "left double quote", "кавычка лапка левая" },
	{ 0x201D, "right double quote", "кавычка лапка правая" }, { 0x2018, "left single quote", "одинарная кавычка левая" },
	{ 0x2019, "right single quote apostrophe", "одинарная кавычка правая апостроф" },
	{ 0x2039, "single left guillemet", "одинарная ёлочка левая" }, { 0x203A, "single right guillemet", "одинарная ёлочка правая" },
	{ 0x2014, "em dash", "тире длинное" }, { 0x2013, "en dash", "тире короткое среднее" },
	{ 0x2011, "non-breaking hyphen", "неразрывный дефис" }, { 0x2026, "ellipsis", "многоточие" },
	{ 0x00B7, "middle dot", "точка посередине" }, { 0x2022, "bullet", "маркер точка списка" },
	{ 0x2023, "triangular bullet", "треугольный маркер" }, { 0x203B, "reference mark", "знак сноски" },
	{ 0x00A7, "section", "параграф раздел" }, { 0x00B6, "pilcrow paragraph", "абзац знак абзаца" },
	{ 0x2020, "dagger", "крест кинжал сноска" }, { 0x2021, "double dagger", "двойной крест" },
	{ 0x00A9, "copyright", "копирайт авторское право" }, { 0x00AE, "registered", "зарегистрировано" },
	{ 0x2122, "trade mark", "товарный знак" }, { 0x2116, "numero number", "номер" },
	{ 0x2103, "degree celsius", "градус цельсия" }, { 0x2109, "degree fahrenheit", "градус фаренгейта" },
	{ 0x00BF, "inverted question", "перевёрнутый вопрос" }, { 0x00A1, "inverted exclamation", "перевёрнутый восклицательный" },
	{ 0x203D, "interrobang", "интерробанг" }, { 0x2042, "asterism", "астеризм" },
	{ 0 }
};

static const Symbol sym_box[] = {
	{ 0x2500, "box horizontal", "рамка горизонтальная" }, { 0x2502, "box vertical", "рамка вертикальная" },
	{ 0x250C, "box down right corner", "рамка угол левый верхний" }, { 0x2510, "box down left corner", "рамка угол правый верхний" },
	{ 0x2514, "box up right corner", "рамка угол левый нижний" }, { 0x2518, "box up left corner", "рамка угол правый нижний" },
	{ 0x251C, "box vertical right", "рамка тройник вправо" }, { 0x2524, "box vertical left", "рамка тройник влево" },
	{ 0x252C, "box down horizontal", "рамка тройник вниз" }, { 0x2534, "box up horizontal", "рамка тройник вверх" },
	{ 0x253C, "box cross", "рамка крест" }, { 0x2550, "box double horizontal", "рамка двойная горизонтальная" },
	{ 0x2551, "box double vertical", "рамка двойная вертикальная" }, { 0x2554, "box double corner", "рамка двойная угол левый верхний" },
	{ 0x2557, "box double corner", "рамка двойная угол правый верхний" }, { 0x255A, "box double corner", "рамка двойная угол левый нижний" },
	{ 0x255D, "box double corner", "рамка двойная угол правый нижний" }, { 0x2560, "box double vertical right", "рамка двойная тройник вправо" },
	{ 0x2563, "box double vertical left", "рамка двойная тройник влево" }, { 0x2566, "box double down", "рамка двойная тройник вниз" },
	{ 0x2569, "box double up", "рамка двойная тройник вверх" }, { 0x256C, "box double cross", "рамка двойная крест" },
	{ 0x256D, "box arc corner", "рамка скруглённый угол" }, { 0x256E, "box arc corner", "рамка скруглённый угол" },
	{ 0x256F, "box arc corner", "рамка скруглённый угол" }, { 0x2570, "box arc corner", "рамка скруглённый угол" },
	{ 0x2501, "box heavy horizontal", "рамка жирная горизонтальная" }, { 0x2503, "box heavy vertical", "рамка жирная вертикальная" },
	{ 0x2591, "light shade", "светлая штриховка" }, { 0x2592, "medium shade", "средняя штриховка" },
	{ 0x2593, "dark shade", "тёмная штриховка" }, { 0x2588, "full block", "полный блок" },
	{ 0x2580, "upper half block", "верхний полублок" }, { 0x2584, "lower half block", "нижний полублок" },
	{ 0x258C, "left half block", "левый полублок" }, { 0x2590, "right half block", "правый полублок" },
	{ 0 }
};

static const Symbol sym_shapes[] = {
	{ 0x25A0, "black square", "чёрный квадрат" }, { 0x25A1, "white square", "белый квадрат" },
	{ 0x25AA, "small black square", "маленький чёрный квадрат" }, { 0x25AB, "small white square", "маленький белый квадрат" },
	{ 0x25B2, "black up triangle", "чёрный треугольник вверх" }, { 0x25B3, "white up triangle", "белый треугольник вверх" },
	{ 0x25BC, "black down triangle", "чёрный треугольник вниз" }, { 0x25BD, "white down triangle", "белый треугольник вниз" },
	{ 0x25C6, "black diamond", "чёрный ромб" }, { 0x25C7, "white diamond", "белый ромб" },
	{ 0x25CB, "white circle", "белый круг" }, { 0x25CF, "black circle", "чёрный круг" },
	{ 0x25CE, "bullseye", "мишень круг в круге" }, { 0x25C9, "fisheye", "круг с точкой" },
	{ 0x25D0, "circle left half black", "круг левая половина" }, { 0x25D1, "circle right half black", "круг правая половина" },
	{ 0x2605, "black star", "чёрная звезда" }, { 0x2606, "white star", "белая звезда" },
	{ 0x2726, "black four pointed star", "четырёхконечная звезда" }, { 0x2727, "white four pointed star", "белая четырёхконечная звезда" },
	{ 0x25AC, "black rectangle", "чёрный прямоугольник" }, { 0x25AD, "white rectangle", "белый прямоугольник" },
	{ 0x25E2, "lower right triangle", "треугольник правый нижний" }, { 0x25E3, "lower left triangle", "треугольник левый нижний" },
	{ 0x25E4, "upper left triangle", "треугольник левый верхний" }, { 0x25E5, "upper right triangle", "треугольник правый верхний" },
	{ 0 }
};

static const Symbol sym_marks[] = {
	{ 0x2713, "check mark tick", "галочка" }, { 0x2714, "heavy check mark", "жирная галочка" },
	{ 0x2717, "ballot x cross", "крестик" }, { 0x2718, "heavy ballot x", "жирный крестик" },
	{ 0x2610, "ballot box", "пустой флажок" }, { 0x2611, "ballot box with check", "флажок с галочкой" },
	{ 0x2612, "ballot box with x", "флажок с крестиком" }, { 0x260E, "telephone", "телефон" },
	{ 0x2709, "envelope", "конверт" }, { 0x2702, "scissors", "ножницы" }, { 0x270E, "pencil", "карандаш" },
	{ 0x2712, "nib pen", "перо ручка" }, { 0x2318, "command key", "клавиша command" },
	{ 0x2325, "option key", "клавиша option" }, { 0x21E7, "shift key", "клавиша shift" },
	{ 0x2303, "control key", "клавиша control" }, { 0x232B, "backspace erase left", "клавиша backspace стереть" },
	{ 0x23CE, "return key", "клавиша enter возврат" }, { 0x238B, "escape key", "клавиша escape" },
	{ 0x21E5, "tab key", "клавиша tab" }, { 0x23FB, "power", "питание" },
	{ 0x26A0, "warning", "внимание предупреждение" }, { 0x2622, "radioactive", "радиация" },
	{ 0x2623, "biohazard", "биологическая опасность" }, { 0x267B, "recycling", "переработка" },
	{ 0x26A1, "high voltage", "высокое напряжение молния" }, { 0x262F, "yin yang", "инь ян" },
	{ 0x262E, "peace", "мир пацифик" }, { 0x2640, "female", "женский" }, { 0x2642, "male", "мужской" },
	{ 0x2600, "sun", "солнце" }, { 0x2601, "cloud", "облако" }, { 0x2602, "umbrella", "зонт" },
	{ 0x2603, "snowman", "снеговик" }, { 0x2744, "snowflake", "снежинка" },
	{ 0 }
};

static const Symbol sym_games[] = {
	{ 0x2660, "spade", "пики" }, { 0x2663, "club", "трефы крести" }, { 0x2665, "heart", "червы" },
	{ 0x2666, "diamond", "бубны" }, { 0x2664, "white spade", "белые пики" }, { 0x2667, "white club", "белые трефы" },
	{ 0x2661, "white heart", "белые червы" }, { 0x2662, "white diamond", "белые бубны" },
	{ 0x2669, "quarter note", "четвертная нота" }, { 0x266A, "eighth note", "восьмая нота" },
	{ 0x266B, "beamed notes", "две ноты" }, { 0x266C, "beamed sixteenth notes", "шестнадцатые ноты" },
	{ 0x266D, "flat", "бемоль" }, { 0x266E, "natural", "бекар" }, { 0x266F, "sharp", "диез" },
	{ 0x2654, "white king chess", "белый король шахматы" }, { 0x2655, "white queen chess", "белый ферзь шахматы" },
	{ 0x2656, "white rook chess", "белая ладья шахматы" }, { 0x2657, "white bishop chess", "белый слон шахматы" },
	{ 0x2658, "white knight chess", "белый конь шахматы" }, { 0x2659, "white pawn chess", "белая пешка шахматы" },
	{ 0x265A, "black king chess", "чёрный король шахматы" }, { 0x265B, "black queen chess", "чёрный ферзь шахматы" },
	{ 0x265C, "black rook chess", "чёрная ладья шахматы" }, { 0x265D, "black bishop chess", "чёрный слон шахматы" },
	{ 0x265E, "black knight chess", "чёрный конь шахматы" }, { 0x265F, "black pawn chess", "чёрная пешка шахматы" },
	{ 0x2680, "die face one", "кубик один" }, { 0x2681, "die face two", "кубик два" },
	{ 0x2682, "die face three", "кубик три" }, { 0x2683, "die face four", "кубик четыре" },
	{ 0x2684, "die face five", "кубик пять" }, { 0x2685, "die face six", "кубик шесть" },
	{ 0 }
};

static const struct {
	const gchar *en, *ru;
	const Symbol *symbols;
} symbol_groups[] = {
	{ "Arrows", "Стрелки", sym_arrows },
	{ "Math", "Математика", sym_math },
	{ "Fractions and indices", "Дроби и индексы", sym_numbers },
	{ "Greek", "Греческие буквы", sym_greek },
	{ "Currencies", "Валюты", sym_currency },
	{ "Typography", "Типографика", sym_typography },
	{ "Box drawing", "Рамки", sym_box },
	{ "Shapes", "Фигуры", sym_shapes },
	{ "Signs", "Знаки", sym_marks },
	{ "Cards, music, chess", "Карты, ноты, шахматы", sym_games },
};

#endif /* _EMOJISYMBOLS_H */
