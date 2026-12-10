rec {
  commit = "8ef45f280c9c7db00c3fbe5bc16d19d5b985815c";
  hash = "sha256:1in2nq5dbd3c2fk9b6pqyj9531s5145nh4y0a31nj3kzjc0mp2cm";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
