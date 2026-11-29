package decaf;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

public final class Main {
    public static void main(String[] args) {
        try {
            run(args);
        } catch (IOException | IllegalArgumentException error) {
            System.err.println(error.getMessage());
            System.exit(1);
        }
    }

    private static void run(String[] args) throws IOException {
        String target = "parse";
        String input;
        if (args.length == 1 && !args[0].startsWith("-")) {
            input = args[0];
        } else if (args.length == 3 && (args[0].equals("-t") || args[0].equals("--target"))
                && !args[2].startsWith("-") && (args[1].equals("scan") || args[1].equals("parse"))) {
            target = args[1];
            input = args[2];
        } else {
            throw new IllegalArgumentException("Usage: java decaf.Main [-t scan|parse] <file>");
        }

        List<Token> tokens = new Lexer().scan(Files.readString(Path.of(input)));
        if (target.equals("scan")) {
            for (Token token : tokens) {
                System.out.println(token.position() + " " + token.kind()
                        + (token.lexeme().isEmpty() ? "" : " " + token.lexeme()));
            }
        } else {
            System.out.println(new Parser(tokens).parse());
        }
    }
}
