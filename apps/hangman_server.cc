#include "socket.hh"

#include <cstdlib>
#include <iostream>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <random>
#include <unordered_map>

using namespace std;

struct Client
{
  shared_ptr<TCPSocket> socket;
  string username;
  string lobby; // home lobby is empty string
};

class HangmanGame
{
  string lobby;
  vector<char> answer;
  vector<uint8_t> guesses = vector<uint8_t>(26); // 0 is unguessed, 1 is incorrect guess, 2 is correct guess
  int num_guesses;
  bool game_active;
  mutex game_mutex;

  void setup_game(){
    num_guesses = 0;
    game_active = true;
    for(int i = 0; i < 26; i++){
      guesses[i] = 0;
    }

    answer = words[dist(gen)];
    display_game_info();
  }

  void guess_letter(shared_ptr<TCPSocket> client, char guess){
    if (guess - 'a' < 0 || guess - 'a' > 25){
      // write to client "SERVER: Invalid guess.\n"
      return;
    }
    if (guesses[guess-'a'] == 0){
      if (find(answer.begin(), answer.end(), guess) == haystack.end()){
        // broadcast "SERVER: username has WRONGLY guessed the letter X.\n"
        guesses[guess-'a'] = 1;
      } else {
        // broadcast "SERVER: username has CORRECTLY guessed the letter X.\n"
        guesses[guess-'a'] = 2;
      }
      num_guesses++;
      display_game_info();
    } else {
      // write to client "SERVER: The letter X has already been guessed.\n"
    }
  }

  void display_game_info(){

    string displayed_answer(game.answer.size(), "-");
    for(int i = 0; i<answer.size(); i++){
      if (guesses[answer[i] - 'a'] == 2){
        displayed_answer[i] = answer[i];
      }
    }

    string guess_status;
    for(int i = 0; i<26; i++){
      if(guesses[i] == 0){
        guess_status += '-';
      } else if (guesses[i] == 1){
        guess_status += "X";
      } else if (guesses[i] == 2){
        guess_status += "+"
      }
    }

    // broadcast
    /*"SERVER: " + displayed_answer 
    + "\n        abcdefghijklmnopqrstuvwxyz\n        " 
    + guess_status
    + "\n        Guesses: " + stoi(num_guesses) + "\n"*/ 
  }

}

vector<Client> clients;
unordered_map<string, HangemanGame> games;
mutex clients_mutex;

vector<string> words;
random_device rd;
mt19937 gen(rd());
uniform_int_distribution<size_t> dist;

string get_username( const shared_ptr<TCPSocket>& socket )
{
  lock_guard<mutex> lock( clients_mutex );
  for ( const auto& client : clients ) {
    if ( client.socket == socket )
      return client.username;
  }

  return "Anon";
}

void broadcast( const string& message,  const string& lobby)
{
  lock_guard<mutex> lock( clients_mutex );
  for ( const auto& client : clients )
    if (client.lobby == lobby){
      client.socket->write( message );
    }
}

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

void load_words(const string& filename) {
    ifstream file(filename);

    if (!file.is_open()) {
        throw runtime_error("Could not open file: " + filename);
    }

    string word;
    while (getline(file, word)) {
      words.push_back(word);
    }
    dist = uniform_int_distribution<size_t>(0, words.size() - 1);
}

void handle_game_command(shared_ptr<TCPSocket> client, string& message){
  lock_guard<mutex> lock(game_mutex);

  if (message.substr(0,6) == "@JOIN "){
    client.lobby = message[6:];
  }
  if (message == "@EXIT"){
    client.lobby = "";
    // write to client
    return;
  }

  string lobby = client.lobby;
  HangmanGame game;

  if (!games.contains(lobby)){
    games[lobby] = HangmanGame();
    set_host(client, lobby);
  }
  
  game = games[lobby];
  
  if (!game.game_active){
    if (message == "@PLAY"){
      // broadcast "SERVER: username has started a new game of hangman.\n"
      game.setup_game();
    } else {
      // write to client "SERVER: No active game.\n"
    }
    return;
  }

  if (message == "@PLAY"){
    // write to client "SERVER: A game of hangman is already in progress.\n"
  }
  else if (message == "@QUIT"){
    // broadcast "SERVER: username has terminated the game."
    game.game_active = false;
  }
  else if (message.size() == 8 && message.substr(0,7) == "@GUESS "){
    game.guess_letter(client, tolower(message[7]));
  }
  else if (message == "@INFO"){
    game.display_game_info();
  }
  else if (message == "@HELP"){
    // write instructions to client;
  } else {
    // write "SERVER: Invalid command. Type @HELP for list of commands.\n"
  }
}

void handle_client( shared_ptr<TCPSocket> client )
{
  string buffer;
  try {
    while ( true ) {
      string data;
      client->read( data );
      if ( data.empty() )
        break;
      buffer += data;

      size_t pos;
      while ( ( pos = buffer.find( '\n' ) ) != string::npos ) {
        string message = buffer.substr( 0, pos );
        buffer.erase( 0, pos + 1 );

        if ( message.empty() )
          continue;

        string username = get_username( client );
        string formatted_message = username + ": " + message + "\n";
        cout << formatted_message;
        broadcast( formatted_message );

        if (message[0] == '@'){
          handle_game_command(client, message);
        }
      }
    }
  } catch ( const exception& e ) {
    cerr << "Client disconnected: " << e.what() << endl;
  }

  string username = get_username( client );
  remove_client( client );
  broadcast( username + " left the chat!\n" );
}

void server( const string& server_name, const string& host, const string& port )
{
  TCPSocket sock;
  sock.set_reuseaddr();
  sock.bind( Address { host, port } );
  sock.listen();

  load_words("hangman_wordbank.txt");

  while ( true ) {
    TCPSocket new_client = sock.accept();
    auto client = make_shared<TCPSocket>( std::move( new_client ) );
    client->write( "Welcome to " + server_name + "!\nEnter username:\n" );
    string username_buffer;
    while ( username_buffer.find( '\n' ) == string::npos ) {
      string data;
      client->read( data );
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

    {
      lock_guard<mutex> lock( clients_mutex );
      clients.push_back( { client, username, "", false } );
    }

    broadcast( username + " joined the chat!\n" );
    handle_game_command(client, "@HELP"); // immediately show client list of commands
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
