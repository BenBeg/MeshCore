#pragma once

namespace mesh {

// Select exactly one local service by destination hash and successful packet
// authentication. The authenticator may reject a truncated-hash candidate,
// allowing the next matching identity to be tried. No allocation or state is
// required; the first authenticated candidate wins.
template <typename IdentityAt, typename DestinationMatches, typename TryAuthenticate>
int findAuthenticatedIdentity(int identity_count, IdentityAt identity_at,
                               DestinationMatches destination_matches,
                               TryAuthenticate try_authenticate) {
  for (int i = 0; i < identity_count; i++) {
    auto* identity = identity_at(i);
    if (identity == nullptr || !destination_matches(identity)) continue;
    if (try_authenticate(identity)) return i;
  }
  return -1;
}

}  // namespace mesh
