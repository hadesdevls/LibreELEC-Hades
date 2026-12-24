/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Unit tests for the owner's final handoff. The separate consent test
// exercises the real modal question and the input observer.
class CGUIDialogYesNo
{
public:
  static auto Confirm(KODI::SETTINGS::PROFILES::PREVIEW::CProfileOwner& owner,
                      uint64_t action,
                      uint64_t now)
  {
    return owner.ConfirmOnTV(action, now);
  }
};

// An in-process viewer and the TV clock. The render, publication, grants,
// profile and file selection logic come from Kodi. No devices or network.
namespace
{
using Owner = V::CProfileOwner;
using Action = Owner::Action;
using Client = Owner::Client;

struct Window
{
  I::CReaders& registry;
  uint64_t BeginPlayerInfo() { return registry.Begin(); }
  auto AcquirePlayerInfo() { return registry.Acquire(); }
  uint64_t FinishPlayerInfo(uint64_t epoch, bool settled, const I::PresentedProfile* frame = nullptr)
  {
    return registry.Finish(epoch, settled, frame);
  }
  auto PresentedPlayerProfile(uint64_t revision) { return registry.Presented(revision); }
};

struct TestTV : Viewer
{
  Window window{home};
  Owner owner;
  Client phone = std::make_shared<const Owner::Viewer>();
  Client second = std::make_shared<const Owner::Viewer>();

  TestTV()
  {
    reader.reset();
    P::example[0].format = P::Format::DV5;
    P::example[1].format = P::Format::DV7;
    P::example[1].video = {3840, 2160, 23976, P::Scan::PROGRESSIVE};
    P::Facts facts;
    facts.kind = P::Kind::DV7;
    facts.video = P::example[1].video;
    P::DecideFor(video, facts);
    Capture(tick);
    display.Start();
    display.m_profileOwner = &owner;
    Submit();
  }

  static void Interrupt(Window* home,
                        Owner* m_profileOwner,
                        std::optional<uint64_t> outputEpoch,
                        [[maybe_unused]] bool force = true)
  {
    // OWNER_INTERRUPT
  }

  static uint64_t Begin(Window* home, [[maybe_unused]] Owner* m_profileOwner)
  {
    // OWNER_PUBLISH
    return detailsEpoch;
  }

  void Publish(bool settled = true)
  {
    const auto now = std::chrono::steady_clock::time_point{std::chrono::milliseconds{tick}};
    const auto readerProfile = display.Collect(video, tick);
    const auto detailsEpoch = Begin(&window, display.m_profileOwner);
    auto* destination = &window;
    auto* m_profileOwner = display.m_profileOwner;
    Send(destination, m_profileOwner, now, detailsEpoch, settled, readerProfile);
  }

  static void Send(Window* home,
                   Owner* m_profileOwner,
                   std::chrono::steady_clock::time_point now,
                   uint64_t detailsEpoch,
                   bool settled,
                   const I::PresentedProfile& readerProfile)
  {
    // OWNER_RECEIVE
  }

  void Clock(uint64_t at)
  {
    tick = at;
    display.Clock(tick);
  }

  uint64_t Invite() { return owner.InviteOnTV(video, 4, tick); }

  uint64_t Grant()
  {
    const auto invitation = Invite();
    const auto request = owner.Request(phone, invitation, tick);
    return owner.AllowOnTV(request, tick);
  }

  auto View() { return owner.Read(phone, tick); }

  uint64_t Start(int slot = 1)
  {
    if (!owner.CompareOnTV(window, Grant(), slot, tick))
      return 0;
    Publish();
    const auto state = View();
    return state ? state->action : 0;
  }

  void Show()
  {
    display.Reload();
    Submit();
    Publish();
  }

  uint64_t Change(Action what, uint64_t ticket)
  {
    return owner.Change(phone, what, ticket, tick);
  }

  uint64_t Preview()
  {
    const auto next = Change(Action::PREVIEW, Start());
    Show();
    const auto state = View();
    return state && state->preview ? next : 0;
  }

  bool Back()
  {
    return !owner.Open() && !V::Active() && !home.Requested({}) &&
           P::DecisionOf(video) == pictureNow.current;
  }
};

void Permission()
{
  TestTV tv;
  auto& owner = tv.owner;
  const auto invitation = tv.Invite();
  tv.Publish();
  Check(invitation && !tv.Invite() && !tv.View() && !tv.home.Requested({}) &&
            !owner.AllowOnTV(invitation, tv.tick) && !owner.Request({}, invitation, tv.tick),
        "an invitation alone cannot read or permit a change");
  const auto request = owner.Request(tv.phone, invitation, tv.tick);
  Check(request && !owner.Request(tv.second, invitation, tv.tick) &&
            !owner.AllowOnTV(invitation, tv.tick) && !owner.CompareOnTV(tv.window, request, 1, tv.tick),
        "one request and explicit acceptance on the TV");
  const auto allow = owner.AllowOnTV(request, tv.tick);
  tv.Publish();
  Check(allow && !tv.View() && !tv.home.Requested({}) && !tv.Change(Action::PREVIEW, allow),
        "acceptance by itself grants no picture changes");
  Check(!owner.CompareOnTV(tv.window, request, 1, tv.tick) &&
            !owner.CompareOnTV(tv.window, allow, 0, tv.tick) &&
            !owner.CompareOnTV(tv.window, allow, 4, tv.tick) &&
            !owner.CompareOnTV(tv.window, allow, 2, tv.tick),
        "the TV chooses a real, distinct slot for this grant");
  const auto reader = tv.home.Acquire();
  const auto receipt = tv.display.Collect(tv.video, tv.tick);
  const auto sample = tv.home.Finish(tv.home.Begin(), true, &receipt);
  const auto old = tv.home.Presented(sample);
  Check(old.read.decision && owner.CompareOnTV(tv.window, allow, 1, tv.tick) &&
            !owner.CompareOnTV(tv.window, allow, 3, tv.tick), "the choice is fixed");
  owner.Receive(old, tv.tick);
  Check(!tv.View() && !V::Active(), "another reader's earlier picture at the same millisecond");
  tv.Publish(false);
  Check(!tv.View() && !V::Active(), "unsettled details cannot start");
  tv.Publish();
  const auto first = tv.View();
  Check(first && first->revision == std::stoull(tv.home.Read(I::DETAIL_REVISION, {})) &&
            first->original == 2 && first->alternate == 1 && !first->preview &&
            !first->pending && !first->inherited, "the next settled A enables comparison");
  const auto action = first ? first->action : 0;
  owner.Disconnect(tv.second);
  Check(!owner.Read(tv.second, tv.tick) && !owner.Change(tv.second, Action::PREVIEW, action, tv.tick) &&
            !owner.Change({}, Action::PREVIEW, action, tv.tick) && tv.View(),
        "a second viewer cannot read, switch or disconnect the first");
  Check(!tv.Change(static_cast<Action>(18), action) && !tv.Change(Action::PROPOSE, action) &&
            !CGUIDialogYesNo::Confirm(owner, action, tv.tick), "no arbitrary action or confirmation of A");
  const auto preview = tv.Change(Action::PREVIEW, action);
  const auto alternate = P::DecisionOf(tv.video);
  tv.Publish();
  Check(preview && alternate != tv.pictureNow.current && !tv.View() &&
            !tv.Change(Action::PROPOSE, preview) && !CGUIDialogYesNo::Confirm(owner, preview, tv.tick),
        "the selection alone cannot be offered for saving");
  tv.display.Reload();
  tv.Submit(true);
  tv.Publish();
  Check(!tv.View() && !tv.Change(Action::PROPOSE, preview), "await B's flip");
  tv.display.Flipped();
  tv.Publish();
  const auto shown = tv.View();
  Check(shown && shown->preview && !shown->pending && shown->action == preview,
        "the viewer sees the actual B");
  TestTV::Interrupt(&tv.window, &owner, tv.home.Pause());
  Check(!tv.View() && !tv.Change(Action::PROPOSE, preview),
        "a forced output update hides the previous confirmation");
  tv.Publish();
  Check(tv.View() && shown && tv.View()->revision > shown->revision && tv.View()->action == preview,
        "the next complete sample has a new revision and the same action");
  const auto serial = V::ForRender(tv.video).sequence;
  const int before = writes;
  const int reloads = D::rereads;
  const auto proposed = tv.Change(Action::PROPOSE, preview);
  const auto result = tv.View();
  Check(proposed && result && result->pending && !tv.Change(Action::PROPOSE, proposed) &&
            !CGUIDialogYesNo::Confirm(owner, preview, tv.tick) && P::DecisionOf(tv.video) == alternate &&
            V::ForRender(tv.video).sequence == serial && D::rereads == reloads &&
            !Choice() && writes == before, "a suggestion never edits the file or reloads B");
  tv.Publish(false);
  Check(!tv.View() && !CGUIDialogYesNo::Confirm(owner, proposed, tv.tick),
        "the confirmation waits for another complete sample");
  tv.Publish();
  const auto verified = CGUIDialogYesNo::Confirm(owner, proposed, tv.tick);
  Check(verified && verified->decision == alternate && !CGUIDialogYesNo::Confirm(owner, proposed, tv.tick) &&
            !tv.owner.Open() && !V::Active() && !Choice() && writes == before &&
            P::DecisionOf(tv.video) == tv.pictureNow.current,
        "only the TV receives the exact offer once without writing a preference");
  Check(reader->valid && tv.home.Requested({}), "the other reader remains active");
  uint64_t generation = verified ? verified->context.account : 0;
  Check(verified && verified->context == tv.pictureNow.context &&
            P::ChooseForFile(verified->selected, generation) &&
            writes == before + 1 && Choice() == P::Chosen{false, "Day"} &&
            files.size() == 1 && !P::ChosenForFile(generation).folder,
        "a simulated second TV gesture can use the existing in-memory movie picker");
}

void ConfirmedChoice()
{
  TestTV tv;
  const auto choice = CGUIDialogYesNo::Confirm(tv.owner, tv.Change(Action::PROPOSE, tv.Preview()), tv.tick);
  Choose(none);
  const auto snapshot = files;
  uint64_t generation = choice ? choice->context.account : 0;
  Check(choice && generation == tv.pictureNow.context.account &&
            !P::ChooseForFile(choice->selected, generation) && Choice() == none && files == snapshot,
        "a local choice after confirmation still wins");

  TestTV names;
  P::example[0].format = P::Format::DV;
  P::example[1].name = P::example[0].name;
  P::Facts facts;
  facts.kind = P::Kind::DV7;
  facts.video = P::example[1].video;
  P::DecideFor(names.video, facts);
  names.Capture(names.tick);
  names.display.Start();
  names.Submit();
  const auto temporary = names.Change(Action::PREVIEW, names.Start(2));
  names.Show();
  const auto ticket = names.Change(Action::PROPOSE, temporary);
  const auto exact = CGUIDialogYesNo::Confirm(names.owner, ticket, names.tick);
  generation = exact ? exact->context.account : 0;
  Check(exact && !exact->selected.variant.empty() && names.pictureNow.current->profile == 0 &&
            P::ChooseForFile(exact->selected, generation) && P::DecisionOf(names.video)->profile == 1 &&
            P::Override(setting, names.video) == 1, "a namesake resolves to the reviewed rule");

  TestTV edited;
  const auto offer = edited.Change(Action::PROPOSE, edited.Preview());
  P::CProfilesSettings::OnSettingChanged(std::make_shared<const P::CSetting>());
  Check(offer && !CGUIDialogYesNo::Confirm(edited.owner, offer, edited.tick) && edited.Back() && files.empty(),
        "the rule editor supersedes a pending offer");
}

void Retired()
{
  TestTV first;
  const auto oldTicket = first.Preview();
  TestTV second;
  const auto current = second.Preview();
  first.owner.CancelOnTV();
  Check(oldTicket && current && oldTicket != current && second.View() &&
            second.View()->preview && P::DecisionOf(second.video)->profile == 0,
        "release of a retired owner cannot end the replacement");
  second.owner.CancelOnTV();
  TestTV late;
  const auto code = late.Invite();
  late.Clock(60004);
  const auto asked = late.owner.Request(late.phone, code, late.tick);
  late.Clock(60005);
  Check(asked && !late.owner.AllowOnTV(asked, late.tick) && late.Back(),
        "request does not renew the invitation");
}

void Reversal()
{
  TestTV tv;
  const auto action = tv.Start();
  const auto preview = tv.Change(Action::PREVIEW, action);
  const auto undo = tv.Change(Action::RESTORE, preview);
  Check(action && preview && undo && !tv.View() && !tv.Change(Action::PREVIEW, undo),
        "undo before the first preview frame");
  tv.Publish();
  Check(!tv.View(), "the previous A does not prove the restored one");
  tv.Show();
  const auto restored = tv.View();
  Check(restored && !restored->preview && restored->action == undo,
        "a fresh flip reports the restoration");
  const auto next = tv.Change(Action::PREVIEW, undo);
  tv.Show();
  const auto offer = tv.Change(Action::PROPOSE, next);
  const auto back = tv.Change(Action::RESTORE, offer);
  tv.Show();
  Check(next && offer && back && !CGUIDialogYesNo::Confirm(tv.owner, offer, tv.tick) &&
            !tv.Change(Action::PREVIEW, undo) && tv.View() && !tv.View()->pending &&
            !tv.View()->preview && !Choice() && files.empty(), "a second gesture cancels a suggestion");
  const auto pending = tv.Change(Action::PREVIEW, back);
  tv.owner.CancelOnTV();
  Check(pending && tv.Back() && files.empty(), "the TV can cancel at any point");
  tv.display.Start();
  tv.Submit();
  const auto again = tv.Start();
  Check(again && again != action && !tv.Change(Action::PREVIEW, action) && tv.View(),
        "a new comparison ignores a delayed action from an earlier one");
}

template<class F>
void Withdraw(F change, const char* label)
{
  TestTV tv;
  const int before = writes;
  const auto preview = tv.Preview();
  const auto offer = tv.Change(Action::PROPOSE, preview);
  change(tv);
  const bool closed = tv.Back();
  Check(preview && offer && closed && !CGUIDialogYesNo::Confirm(tv.owner, offer, tv.tick) &&
            !tv.Change(Action::RESTORE, offer) && writes == before && files.empty(), label);
}

void Expiry()
{
  TestTV tv;
  const auto invite = tv.Invite();
  tv.Clock(60005);
  Check(invite && tv.Back() && !tv.owner.Request(tv.phone, invite, tv.tick), "invitation timeout");
  const auto request = tv.owner.Request(tv.phone, tv.Invite(), tv.tick);
  tv.Clock(120005);
  Check(request && tv.Back() && !tv.owner.AllowOnTV(request, tv.tick), "pending request timeout");
  const auto allow = tv.Grant();
  tv.Clock(720005);
  Check(allow && tv.Back() && !tv.owner.CompareOnTV(tv.window, allow, 1, tv.tick),
        "approval alone cannot extend the idle deadline");
  const auto permission = tv.Grant();
  const bool armed = tv.owner.CompareOnTV(tv.window, permission, 1, tv.tick);
  tv.Clock(721505);
  Check(armed && tv.Back(), "no first picture before the deadline");
  TestTV longPause;
  bool valid = longPause.Preview() != 0;
  for (uint64_t now = 505; now < 600005; now += 500)
  {
    longPause.Clock(now);
    longPause.Publish();
    const auto state = longPause.View();
    valid = valid && state && state->preview && state->warn == (now >= 570005);
  }
  longPause.Clock(600005);
  Check(valid && longPause.Back(), "warning at thirty seconds and no renewal from observation");
  TestTV active;
  uint64_t ticket = active.Preview();
  bool alternate = true;
  valid = ticket != 0;
  for (uint64_t now = 505; now < 14400005; now += 500)
  {
    active.Clock(now);
    active.Publish();
    if ((now - 5) % 300000 == 0)
    {
      alternate = !alternate;
      ticket = active.Change(alternate ? Action::PREVIEW : Action::RESTORE, ticket);
      active.Show();
      valid = valid && ticket;
    }
  }
  active.Clock(14400005);
  Check(valid && active.Back(), "four hours including repeated accepted gestures");
}

void LocalChoice()
{
  TestTV tv;
  const auto offer = tv.Change(Action::PROPOSE, tv.Preview());
  auto generation = tv.pictureNow.context.account;
  const bool local = P::ChooseForFile(none, generation);
  Check(offer && local && !CGUIDialogYesNo::Confirm(tv.owner, offer, tv.tick) && !tv.owner.Open() &&
            !V::Active() && Choice() == none && P::DecisionOf(tv.video)->profile == -1,
        "an explicit movie choice wins over the suggestion");
  TestTV changed;
  const auto early = changed.Grant();
  Choose(none);
  Check(early && !changed.owner.CompareOnTV(changed.window, early, 1, changed.tick) &&
            !changed.owner.Open() && Choice() == none, "changed selection before the permission");
  TestTV restart;
  Check(!restart.Start(3) && restart.Back(), "restart-only setting");
  TestTV bad;
  bad.display.processing.curve = 1;
  Check(!bad.Start() && bad.Back(), "the live publisher supplies its actual curve");
  TestTV folder;
  const P::Chosen night{false, "Night"};
  generation = folder.pictureNow.context.account;
  const bool chosen = P::ChooseForFile(night, generation, P::Scope::FOLDER);
  folder.Capture(folder.tick);
  folder.display.Start();
  folder.Submit();
  const int before = writes;
  const auto snapshot = files;
  const auto first = folder.Start();
  const auto state = folder.View();
  const auto temporary = folder.Change(Action::PREVIEW, first);
  folder.owner.Disconnect(folder.phone);
  Check(chosen && state && state->inherited && temporary && folder.Back() &&
            files == snapshot && writes == before, "preserve the inherited folder choice");
}
} // namespace

int main()
{
  Permission();
  ConfirmedChoice();
  Retired();
  Reversal();
  Expiry();
  LocalChoice();
  Withdraw([](TestTV& tv) { tv.owner.Disconnect(tv.phone); }, "disconnect");
  Withdraw([](TestTV& tv) { tv.phone.reset(); tv.Clock(505); }, "viewer lost without a final request");
  Withdraw([](TestTV& tv) { tv.display.Release(); }, "the native output ends");
  Withdraw([](TestTV& tv) { tv.home.Clear(); tv.Clock(505); }, "Home cleared");
  Withdraw([](TestTV& tv) { tv.display.m_displayAsleep = true; tv.Clock(505); }, "sleep");
  Withdraw([](TestTV& tv) { ++tv.display.m_displayDeclaresGen; tv.Clock(505); }, "another screen");
  Withdraw([](TestTV& tv) { ++D::current; tv.Clock(505); }, "a different movie");
  Withdraw([](TestTV& tv) { tv.Clock(4); }, "backward clock");
  Withdraw([](TestTV& tv) { tv.Clock(1505); }, "no new details at the deadline");
  Withdraw([](TestTV& tv) { tv.display.m_outputHandover.low = true; tv.Clock(505); },
           "switch to low latency");
  Withdraw([](TestTV& tv) { CSpecialProtocol::SetProfilePath("/test/"); tv.Clock(505); },
           "reopened user profile");
  std::printf("PROFILE OWNER %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
