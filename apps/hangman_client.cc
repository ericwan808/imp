#include "socket.hh"

#include <cstdlib>
#include <iostream>
#include <span>
#include <string>
#include <thread>

using namespace std;

void receive_messages( TCPSocket& socket )
{
  string buffer;
  while ( true ) {
    string data;
    socket.read( data );
    if ( data.empty() )
      break;
    buffer += data;

    size_t pos;
    while ( ( pos = buffer.find( '\n' ) ) != string::npos ) {
      string message = buffer.substr( 0, pos );
      buffer.erase( 0, pos + 1 );
      cout << message << endl;
    }
  }
}

void send_messages( TCPSocket& socket )
{
  string message;
  while ( getline( cin, message ) )
    socket.write( message + "\n" );
}

void client( const string& server_host, const string& port )
{
  TCPSocket connecting_socket;
  const Address peer { server_host, port };
  connecting_socket.connect( peer );
  cout << "Connected to " << connecting_socket.peer_address().to_string() << endl;

  string received;
  connecting_socket.read( received );
  cout << received;

  string username;
  cout << "> ";
  getline( cin, username );
  connecting_socket.write( username + "\n" );

  thread receiver( receive_messages, ref( connecting_socket ) );
  send_messages( connecting_socket );
  receiver.join();
}

int main( int argc, char* argv[] )
{
  try {
    if ( argc <= 0 )
      abort();

    auto args = span( argv, argc );
    if ( argc != 3 ) {
      cerr << "Usage: " << args.front() << " <server_host> <port>\n";
      return EXIT_FAILURE;
    }

    const string server_host { args[1] };
    const string port { args[2] };
    client( server_host, port );
  } catch ( const exception& e ) {
    cerr << e.what() << "\n";
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
