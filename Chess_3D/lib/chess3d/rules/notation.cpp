#include "chess3d/rules/notation.hpp"

namespace chess {

namespace {

constexpr std::string_view suffixes = "+#!?";

bool isFile(char c) { return c >= 'a' && c <= 'h'; }
bool isRank(char c) { return c >= '1' && c <= '8'; }

char checkMark(const Position& position, Move move) {
    Position after = position;
    after.play(move);
    if (!after.inCheck()) return '\0';
    return after.hasLegalMove() ? '+' : '#';
}

/// What a text says about a move. Parts that are not given are noSquare or -1.
struct Description {
    Kind kind = Kind::Pawn;
    int fromFile = -1;
    int fromRank = -1;
    Square to = noSquare;
    Kind promotion = Kind::None;
    bool anyKind = false;  // coordinates do not name the piece
    bool capture = false;
};

/// Reads everything except castling. False if the text does not have the form of a move.
bool describe(std::string_view text, Description& d) {
    if (!text.empty() && kindOf(text.front()) != Kind::None) {
        d.kind = kindOf(text.front());
        text.remove_prefix(1);
    }
    if (d.kind == Kind::Pawn && text.size() >= 3) {
        const char last = text.back();
        Kind promotion = kindOf(last);
        // A small letter can only be the piece of a promotion here, because a move ends with the number of a rank.
        if (last >= 'a' && last <= 'z') promotion = kindOf(static_cast<char>(last - 'a' + 'A'));
        if (promotion != Kind::None) {
            d.promotion = promotion;
            text.remove_suffix(1);
            if (text.back() == '=') text.remove_suffix(1);
        }
    }
    if (text.size() < 2 || !isRank(text.back()) || !isFile(text[text.size() - 2])) return false;
    d.to = makeSquare(text[text.size() - 2] - 'a', text.back() - '1');
    text.remove_suffix(2);
    if (!text.empty() && (text.back() == 'x' || text.back() == '-')) {
        d.capture = text.back() == 'x';
        text.remove_suffix(1);
    }
    if (!text.empty() && isFile(text.front())) {
        d.fromFile = text.front() - 'a';
        text.remove_prefix(1);
    }
    if (!text.empty() && isRank(text.front())) {
        d.fromRank = text.front() - '1';
        text.remove_prefix(1);
    }
    return text.empty();
}

std::string sideName(Color c) { return c == Color::White ? "White" : "Black"; }

}  // namespace

std::string toCoordinates(Move move) {
    std::string text = squareName(move.from()) + squareName(move.to());
    if (move.promotion() != Kind::None) text += static_cast<char>(letterOf(move.promotion()) - 'A' + 'a');
    return text;
}

std::string toSan(const Position& position, Move move) {
    std::string text;
    if (move.sort() == Move::Castling) {
        text = move.to() > move.from() ? "O-O" : "O-O-O";
    } else {
        const Kind kind = position.at(move.from()).kind;
        const bool capture = position.isCapture(move);
        if (kind == Kind::Pawn) {
            if (capture) text += static_cast<char>('a' + fileOf(move.from()));
        } else {
            text += letterOf(kind);
            bool rivals = false;
            bool sameFile = false;
            bool sameRank = false;
            MoveList list;
            position.legalMoves(list);
            for (Move other : list) {
                if (other.to() != move.to() || other.from() == move.from() || position.at(other.from()).kind != kind) continue;
                rivals = true;
                sameFile |= fileOf(other.from()) == fileOf(move.from());
                sameRank |= rankOf(other.from()) == rankOf(move.from());
            }
            if (rivals && (!sameFile || sameRank)) text += static_cast<char>('a' + fileOf(move.from()));
            if (rivals && sameFile) text += static_cast<char>('1' + rankOf(move.from()));
        }
        if (capture) text += 'x';
        text += squareName(move.to());
        if (move.promotion() != Kind::None) {
            text += '=';
            text += letterOf(move.promotion());
        }
    }
    if (const char mark = checkMark(position, move)) text += mark;
    return text;
}

Move parseMove(const Position& position, std::string_view text, std::string& error) {
    while (!text.empty() && suffixes.find(text.back()) != std::string_view::npos) text.remove_suffix(1);
    MoveList list;
    position.legalMoves(list);
    const auto refuse = [&error](std::string reason) {
        error = std::move(reason);
        return Move{};
    };

    const bool castlesShort = text == "O-O" || text == "0-0" || text == "o-o";
    const bool castlesLong = text == "O-O-O" || text == "0-0-0" || text == "o-o-o";
    if (castlesShort || castlesLong) {
        for (Move m : list)
            if (m.sort() == Move::Castling && (m.to() > m.from()) == castlesShort) return m;
        return refuse("castling is not possible here");
    }

    Description d;
    if (!describe(text, d)) return refuse("this is not the form of a move, for example Nf3, exd5, O-O, e8=Q or g1f3");
    d.anyKind = d.kind == Kind::Pawn && d.fromFile >= 0 && d.fromRank >= 0;
    if (d.promotion == Kind::King || d.promotion == Kind::Pawn) return refuse("a pawn can become a queen, rook, bishop or knight only");

    Move found{};
    int matches = 0;
    bool needsPromotion = false;
    std::string choices;
    for (Move m : list) {
        const Kind kind = position.at(m.from()).kind;
        if (m.to() != d.to || (!d.anyKind && kind != d.kind)) continue;
        if (d.fromFile >= 0 && fileOf(m.from()) != d.fromFile) continue;
        if (d.fromRank >= 0 && rankOf(m.from()) != d.fromRank) continue;
        // "Kg1" is a step of the king and never castling; "e1g1" is castling.
        if (m.sort() == Move::Castling && !d.anyKind) continue;
        // A pawn that changes its file captures, and that has to be said: "d5" is never "exd5".
        if (kind == Kind::Pawn && d.fromFile < 0 && fileOf(m.from()) != fileOf(m.to())) continue;
        if (d.capture && !position.isCapture(m)) continue;
        if (m.promotion() != d.promotion) {
            needsPromotion |= d.promotion == Kind::None;
            continue;
        }
        found = m;
        ++matches;
        if (matches <= 4) choices += (matches > 1 ? " or " : "") + toSan(position, m);
    }
    if (matches == 1) return found;
    if (matches > 1) return refuse("the move is ambiguous: " + choices);
    if (needsPromotion) return refuse("the piece of the promotion is missing, for example " + squareName(d.to) + "=Q");
    if (d.anyKind) {
        const Square from = makeSquare(d.fromFile, d.fromRank);
        const Piece p = position.at(from);
        if (!p) return refuse("there is no piece on " + squareName(from));
        if (p.color != position.turn()) return refuse("it is the turn of " + sideName(position.turn()));
    }
    return refuse(position.inCheck() ? "the move is not legal, the king is in check" : "the move is not legal in this position");
}

}  // namespace chess
