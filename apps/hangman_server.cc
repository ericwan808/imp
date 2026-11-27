#include "socket.hh"

#include <cstdlib>
#include <iostream>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

using namespace std;

struct Client
{
  shared_ptr<TCPSocket> socket;
  string username;
};

vector<Client> clients;
mutex clients_mutex;

string get_username( const shared_ptr<TCPSocket>& socket )
{
  lock_guard<mutex> lock( clients_mutex );
  for ( const auto& client : clients ) {
    if ( client.socket == socket )
      return client.username;
  }

  return "Anon";
}

void broadcast( const string& message )
{
  lock_guard<mutex> lock( clients_mutex );
  for ( const auto& client : clients )
    client.socket->write( message );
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
      clients.push_back( { client, username } );
    }

    broadcast( username + " joined the chat!\n" );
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
