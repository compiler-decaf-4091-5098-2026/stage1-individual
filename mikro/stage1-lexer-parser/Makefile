CXX      = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -O2
OBJS     = lexer.o parser.o main.o

decaf: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

%.o: %.cpp decaf.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) decaf