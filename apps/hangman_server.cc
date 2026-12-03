#include "socket.hh"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

using namespace std;

const vector<string> stages = {
  R"(
      +---+
      |   |
          |
          |
          |
          |
    =========
)",
  R"(
      +---+
      |   |
      O   |
          |
          |
          |
    =========
)",
  R"(
      +---+
      |   |
      O   |
      |   |
          |
          |
    =========
)",
  R"(
      +---+
      |   |
      O   |
     /|   |
          |
          |
    =========
)",
  R"(
      +---+
      |   |
      O   |
     /|\  |
          |
          |
    =========
)",
  R"(
      +---+
      |   |
      O   |
     /|\  |
     /    |
          |
    =========
)",
  R"(
      +---+
      |   |
      O   |
     /|\  |
     / \  |
          |
    =========
)" };

string get_color( int textColor )
{
  return "\033[" + to_string( textColor ) + "m";
}

struct Client
{
  shared_ptr<TCPSocket> socket;
  string username;
  string lobby; // home lobby is empty string
};

vector<Client> clients;
mutex clients_mutex;

vector<string> words;
random_device rd;
mt19937 gen( rd() );
uniform_int_distribution<size_t> dist;

void broadcast( const string& message, const string& lobby )
{
  lock_guard<mutex> lock( clients_mutex );
  for ( const auto& client : clients )
    if ( client.lobby == lobby ) {
      client.socket->write( message );
    }
}

class HangmanGame
{

  string answer {};
  vector<uint8_t> guesses = vector<uint8_t>( 26 ); // 0 is unguessed, 1 is incorrect guess, 2 is correct guess
  int num_guesses = 0;

public:
  string lobby {};
  bool game_active = false;
  mutex game_mutex {};
  shared_ptr<TCPSocket> game_host {}; // using socket as unique identifier for game_host

  explicit HangmanGame( string lobby_name ) : lobby( lobby_name ) {}

  string removeSpecialCharacter( string s )

  {

    string ans = "";

    for ( auto ch : s ) {

      if ( isalpha( ch ) )

        ans += ch;
    }

    return ans;
  }

  void setup_game( Client& client, string answ )
  {
    num_guesses = 0;
    game_active = true;

    for ( int i = 0; i < 26; i++ ) {
      guesses[i] = 0;
    }

    game_host = client.socket;
    unsigned before = answ.size();
    answ = removeSpecialCharacter( answ );

    if ( answ.size() < before )
      broadcast( "SERVER: Removed illegal characters from the answer.\n", lobby );
    if ( !answ.empty() ) {
      answer = answ;
    } else {
      answer = words[dist( gen )];
    }

    display_game_info();
  }

  bool guess_letter( Client& client, char guess )
  {
    if ( guess - 'a' < 0 || guess - 'a' > 25 ) {
      client.socket->write( get_color( 31 ) + "SERVER: Invalid guess." + get_color( 0 ) + "\n" );
      return true;
    }
    if ( guesses[guess - 'a'] == 0 ) {
      if ( find( answer.begin(), answer.end(), guess ) == answer.end() ) {
        broadcast( get_color( 33 ) + "SERVER: " + client.username + " has WRONGLY guessed the letter " + guess + "."
                     + get_color( 0 ) + "\n",
                   lobby );
        guesses[guess - 'a'] = 1;

        unsigned wrong_guesses = 0;
        for ( int i = 0; i < 26; i++ ) {
          if (guesses[i] == 1){
            wrong_guesses++;
          }
        }
        broadcast( stages[wrong_guesses - 1], lobby );
        if ( wrong_guesses >= 7 ) {
          // end game
          broadcast( get_color( 33 ) + "SERVER: You lost. The word was " + answer + "." + get_color( 0 ) + "\n",
                     lobby );
          return false;
        }
      } else {
        broadcast( get_color( 32 ) + "SERVER: " + client.username + " has CORRECTLY guessed the letter " + guess
                     + "!" + get_color( 0 ) + "\n",
                   lobby );
        guesses[guess - 'a'] = 2;
      }
      num_guesses++;
      display_game_info();
    } else {
      client.socket->write( get_color( 31 ) + "SERVER: The letter " + string { guess }
                            + " has already been guessed." + get_color( 0 ) + "\n" );
    }

    return true;
  }

  void display_game_info()
  {
    bool win = true;
    string displayed_answer( answer.size(), '-' );
    for ( size_t i = 0; i < answer.size(); i++ ) {
      if ( guesses[answer[i] - 'a'] == 2 ) {
        displayed_answer[i] = answer[i];
      } else {
        win = false;
      }
    }

    string guess_status;
    for ( size_t i = 0; i < 26; i++ ) {
      if ( guesses[i] == 0 ) {
        guess_status += '-';
      } else if ( guesses[i] == 1 ) {
        guess_status += "X";
      } else if ( guesses[i] == 2 ) {
        guess_status += "+";
      }
    }

    string info_str = "SERVER: " + displayed_answer + "\n        abcdefghijklmnopqrstuvwxyz\n        "
                      + guess_status + "\n        Guesses: " + to_string( num_guesses ) + "\n";

    broadcast( info_str, lobby );

    if ( win ) {
      game_active = false;
      broadcast( get_color( 32 ) + "SERVER: Game won using " + to_string( num_guesses ) + " guesses."
                   + get_color( 0 ) + "\n",
                 lobby );
    }
  }
};

unordered_map<string, HangmanGame> games;
mutex games_mutex;

void remove_client( const shared_ptr<TCPSocket>& socket )
{
  lock_guard<mutex> lock( clients_mutex );
  for ( auto it = clients.begin(); it != clients.end(); ) {
    if ( it->socket == socket )
      it = clients.erase( it );
    else
      it++;
  }
}

void set_lobby_global( Client& client, const string& lobby )
{
  lock_guard<mutex> lock( clients_mutex );
  for ( auto& c : clients ) {
    if ( c.socket == client.socket )
      c.lobby = lobby;
  }
}

void load_words( const string& filename )
{
  ifstream file( filesystem::current_path() / "apps" / filename );

  if ( !file.is_open() ) {
    throw runtime_error( "Could not open file: " + filename );
  }

  string word;
  while ( getline( file, word ) ) {
    words.push_back( word );
  }
  dist = uniform_int_distribution<size_t>( 0, words.size() - 1 );
}

HangmanGame& get_game( const string& lobby )
{
  lock_guard<mutex> lock( games_mutex );
  if ( !games.contains( lobby ) ) {
    games.emplace( lobby, lobby );
  }

  return games.at( lobby );
}

void handle_game_command( Client& client, string& message )
{
  if ( message.size() >= 7 && message.substr( 0, 6 ) == "@JOIN " ) {
    set_lobby_global( client, message.substr( 6 ) );
    client.lobby = message.substr( 6 );
    client.socket->write( get_color( 32 ) + "SERVER: You have joined " + client.lobby + "." + get_color( 0 )
                          + "\n" );
    broadcast( get_color( 32 ) + "SERVER: " + client.username + " joined the " + client.lobby + "!" + get_color( 0 )
                 + "\n",
               client.lobby );
    return;
  }
  if ( message == "@EXIT" ) {
    if ( client.lobby == "" ) {
      client.socket->write( get_color( 31 ) + "SERVER: You are in the home lobby." + get_color( 0 ) + "\n" );
      return;
    }
    client.socket->write( get_color( 33 ) + "SERVER: You have left " + client.lobby + "." + get_color( 0 ) + "\n" );
    set_lobby_global( client, "" );
    client.lobby = "";
    return;
  }

  string lobby = client.lobby;
  HangmanGame& game = get_game( lobby );

  lock_guard<mutex> lock( game.game_mutex );

  if ( !game.game_active ) {
    if ( message.size() >= 7 && message.substr( 0, 6 ) == "@PLAY " ) {
      broadcast( get_color( 32 ) + "SERVER: " + client.username + " has started a new game of hangman."
                   + get_color( 0 ) + "\n",
                 lobby );
      string answer = message.substr( 6 );
      game.setup_game( client, answer );
    } else if ( message == "@PLAY" ) {
      broadcast( get_color( 32 ) + "SERVER: " + client.username + " has started a new game of hangman."
                   + get_color( 0 ) + "\n",
                 lobby );
      game.setup_game( client, "" );
    } else {
      client.socket->write( get_color( 31 ) + "SERVER: No active game. Start one with @PLAY." + get_color( 0 )
                            + "\n" );
    }
    return;
  }

  if ( message.substr( 0, 6 ) == "@PLAY " ) {
    client.socket->write( get_color( 31 ) + "SERVER: A game of hangman is already in progress in this lobby."
                          + get_color( 0 ) + "\n" );
  } else if ( message == "@QUIT" ) {
    if ( client.socket == game.game_host ) {
      broadcast( get_color( 33 ) + "SERVER: " + client.username + " has terminated the game." + get_color( 0 )
                   + "\n",
                 lobby );
      game.game_active = false;
    } else {
      client.socket->write( get_color( 31 ) + "SERVER: You cannot terminate the game." + get_color( 0 ) + "\n" );
    }

  } else if ( message.size() == 8 && message.substr( 0, 7 ) == "@GUESS " ) {
    game.game_active = game.guess_letter( client, tolower( message[7] ) );
  } else if ( message == "@INFO" ) {
    game.display_game_info();
  } else if ( message == "@HELP" ) {
    client.socket->write(
      get_color( 33 )
      + "SERVER: @PLAY [secretword] to start a new game\n        @QUIT to terminate a game if you are the host\n   "
        "  "
        "   @GUESS [letter] to guess a letter\n        @INFO to display current game state\n        @HELP to show "
        "this list of commands\n        @JOIN [lobby] to join a lobby\n        @EXIT to leave a lobby"
      + get_color( 0 ) + "\n" );
  } else {
    client.socket->write( get_color( 31 ) + "SERVER: Invalid command. Type @HELP for list of commands."
                          + get_color( 0 ) + "\n" );
  }
}

void handle_client( Client client )
{
  string buffer;
  try {
    while ( true ) {
      string data;
      client.socket->read( data );
      if ( data.empty() )
        break;
      buffer += data;

      size_t pos;
      while ( ( pos = buffer.find( '\n' ) ) != string::npos ) {
        string message = buffer.substr( 0, pos );
        buffer.erase( 0, pos + 1 );

        if ( message.empty() )
          continue;

        string formatted_message = client.username + ": " + message + "\n";
        if ( message.substr( 0, 5 ) == "@PLAY" ) {
          formatted_message = client.username + ": @PLAY ****\n";
        }
        cout << formatted_message;

        broadcast( formatted_message, client.lobby );

        if ( message[0] == '@' ) {
          handle_game_command( client, message );
        }
      }
    }
  } catch ( const exception& e ) {
    cerr << "Client disconnected: " << e.what() << endl;
  }

  remove_client( client.socket );
  broadcast( "SERVER: " + client.username + " left the chat!\n", client.lobby );
}

void server( const string& server_name, const string& host, const string& port )
{
  TCPSocket sock;
  sock.set_reuseaddr();
  sock.bind( Address { host, port } );
  sock.listen();

  load_words( "./hangman_wordbank.txt" );

  while ( true ) {
    TCPSocket new_client = sock.accept();
    auto client_sock = make_shared<TCPSocket>( std::move( new_client ) );
    client_sock->write( "Welcome to " + server_name + "!\nEnter username:\n" );
    string username_buffer;
    while ( username_buffer.find( '\n' ) == string::npos ) {
      string data;
      client_sock->read( data );
      if ( data.empty() )
        break;
      username_buffer += data;
    }

    size_t pos = username_buffer.find( '\n' );
    if ( pos == string::npos )
      continue;

    string username = username_buffer.substr( 0, pos );
    if ( username.empty() )
      username = "Anon";

    Client client = { client_sock, username, "" };
    {
      lock_guard<mutex> lock( clients_mutex );
      clients.push_back( client );
    }

    broadcast( "SERVER: " + username + " joined the chat!\n", client.lobby );
    thread worker( handle_client, client );
    worker.detach();
  }
}

int main( int argc, char* argv[] )
{
  try {
    if ( argc <= 0 )
      abort();

    auto args = span( argv, argc );
    if ( argc != 4 ) {
      cerr << "Usage: " << args.front() << " <server_name> <host> <port>\n";
      return EXIT_FAILURE;
    }

    const string server_name { args[1] };
    const string host { args[2] };
    const string port { args[3] };

    cout << "Running server \"" << server_name << "\" on " << host << ":" << port << "." << endl;

    server( server_name, host, port );
  } catch ( const exception& e ) {
    cerr << e.what() << "\n";
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
