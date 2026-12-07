rec {
  commit = "ec5d047bcea7fa95e41fdd0db7d17d59ca3047dd";
  hash = "sha256:0rx8f9bjrllmmyymbzmw4njvr6q6748ca22mjf1h8kkjhx9pl5ri";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
