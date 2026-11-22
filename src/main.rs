mod compositor;
mod config;
mod input;
mod state;
mod wayland;
mod window;

fn main() {
    if let Err(error) = compositor::run() {
        eprintln!("silenwm: {error}");
        std::process::exit(1);
    }
}
