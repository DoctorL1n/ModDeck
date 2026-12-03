# Setting up accounts, reports and the owner panel

ModDeck uses **Supabase** (free plan) for:

- **Sign in with Discord** (profile picture + name in the top-right)
- **Problem reports** — users report a broken mod; the report automatically includes their game build, mod version and ModDeck version
- **Mod status** — you set *Working / Testing / Updating / Broken* and the game build a mod is updated for; every ModDeck user sees it live
- **Owner panel** — only you can see all reports, change their status and reply

The app works without this (library, game pages, loading mods); only the online features stay off.

It takes about 10 minutes.

## 1. Create the Supabase project

1. Go to <https://supabase.com>, sign up, and click **New project** (Free plan is fine).
2. Pick a name (e.g. `moddeck`), a database password (save it somewhere), and the region closest to you.
3. Wait for the project to finish setting up.

> Free projects pause after 7 days with no activity. If that happens, open the dashboard and click **Restore**.

## 2. Create the database tables

1. In Supabase open **SQL Editor → New query**.
2. Paste the whole content of [`supabase/schema.sql`](../supabase/schema.sql) and click **Run**.

This creates the `profiles`, `mods` and `reports` tables and every security rule. Running it again is safe.

## 3. Create the Discord app

1. Go to <https://discord.com/developers/applications> → **New Application** → name it `ModDeck`.
2. Open **OAuth2**. Copy the **Client ID**, then click **Reset Secret** and copy the **Client Secret**.
3. Under **Redirects** add (replace `YOUR-PROJECT-REF` with your Supabase project id, visible in its URL):

   ```
   https://YOUR-PROJECT-REF.supabase.co/auth/v1/callback
   ```

4. Save.

## 4. Turn on Discord login in Supabase

1. Supabase → **Authentication → Sign In / Providers → Discord**.
2. Enable it, paste the Client ID and Client Secret, save.
3. Supabase → **Authentication → URL Configuration**:
   - **Site URL**: `http://127.0.0.1:47321/auth/callback`
   - **Redirect URLs** → add: `http://127.0.0.1:47321/auth/callback`

ModDeck opens Discord login in your browser; after you approve, the browser comes back to that local address and ModDeck finishes the sign-in.

## 5. Put the keys in ModDeck

1. Supabase → **Project Settings → API Keys** (or **Data API**). Copy the **Project URL** and the **publishable key** (`sb_publishable_…`; older projects call it the `anon` key).
2. In the ModDeck folder, copy `.env.example` to `.env` and fill in both values.
3. Restart `npm run dev`.

The publishable key is meant to be public and is built into the app. Never put the `service_role` / secret key in the app.

## 6. Make yourself the owner

1. In ModDeck click **Sign in with Discord** (top-right) and log in.
2. In Supabase **SQL Editor** run (use your Discord username, without the @):

   ```sql
   update public.profiles set role = 'owner' where username = 'your_discord_username';
   ```

3. In ModDeck, log out and back in. The **Owner Panel** tab appears in the top bar, and the mod pages show your Discord name and avatar under **Mod by**.

You can't make yourself owner from inside the app; that's intentional.

## Using the owner panel

- **Mods**: set the status, the *Updated for game build* (the **Mine** button fills in the build installed on your PC), the mod version, and an optional note shown on the mod page. Click **Save**; every user sees the change live.
- **Problem reports**: filter by status or mod. A report's game build shows in amber when it isn't the build the mod supports, which usually means the game updated. Change the status (Open → Investigating → Fixed) and type a reply; the reporter sees both under **My reports**.
