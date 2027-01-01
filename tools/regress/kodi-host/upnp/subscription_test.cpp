// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// subscription_test.cpp: the subscriptions of Platinum's control point (PltCtrlPoint.cpp, PltEvent.cpp, built here with
// AddressSanitizer) to the events of a device that leaves the network: the answer to a subscription that comes when its
// device is gone, the events sent to it afterwards, a device that is back as another object, one inside another with
// the same UUID, and a service subscribed to twice. Without a network: the answers and the events are given by hand.
// (built with -fno-access-control: what the tasks of Platinum call is private)

#include "Neptune.h"
#include "PltCtrlPoint.h"
#include "PltDeviceData.h"
#include "PltEvent.h"
#include "PltService.h"
#include "PltUPnP.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{
int failed = 0, checks = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  failed += !ok;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  std::fflush(stdout);
}

constexpr const char* SCPD =
    "<?xml version=\"1.0\"?><scpd xmlns=\"urn:schemas-upnp-org:service-1-0\"><specVersion><major>1</major><minor>0</minor>"
    "</specVersion><actionList><action><name>GetIt</name></action></actionList><serviceStateTable><stateVariable "
    "sendEvents=\"yes\"><name>SystemUpdateID</name><dataType>ui4</dataType></stateVariable></serviceStateTable></scpd>";

struct Listener : PLT_CtrlPointListener
{
  std::vector<std::string> events;
  NPT_Result OnDeviceAdded(PLT_DeviceDataReference&) override { return NPT_SUCCESS; }
  NPT_Result OnDeviceRemoved(PLT_DeviceDataReference&) override { return NPT_SUCCESS; }
  NPT_Result OnActionResponse(NPT_Result, PLT_ActionReference&, void*) override { return NPT_SUCCESS; }
  NPT_Result OnEventNotify(PLT_Service* service, NPT_List<PLT_StateVariable*>* vars) override
  {
    for (auto var = vars->GetFirstItem(); var; ++var)
      events.push_back(std::string(service->GetServiceID().GetChars()) + " " + (*var)->GetName().GetChars() + "=" +
                       (*var)->GetValue().GetChars());
    return NPT_SUCCESS;
  }
};

PLT_DeviceDataReference Device(const char* uuid, const char* service)
{
  PLT_DeviceDataReference device(new PLT_DeviceData(NPT_HttpUrl("http://127.0.0.1:1/description.xml"), uuid));
  auto* one = new PLT_Service(device.AsPointer(), "urn:schemas-upnp-org:service:ContentDirectory:1", service,
                              "ContentDirectory");
  one->SetSCPDXML(SCPD);
  device->AddService(one);
  return device;
}

struct ControlPoint
{
  Listener listener;
  PLT_CtrlPoint point;
  NPT_HttpRequestContext context;

  ControlPoint() { point.AddListener(&listener); }

  void Add(PLT_DeviceDataReference& device) { point.m_RootDevices.Add(device); }
  // The answer to SUBSCRIBE, as PLT_CtrlPointSubscribeEventTask gives it: it holds the device until then
  void Answer(PLT_Service* service, const char* sid, int status = 200)
  {
    NPT_HttpRequest request("http://127.0.0.1:1/events", "SUBSCRIBE", NPT_HTTP_PROTOCOL_1_1);
    NPT_HttpResponse response(status, "OK", NPT_HTTP_PROTOCOL_1_1);
    PLT_UPnPMessageHelper::SetSID(response, sid);
    PLT_UPnPMessageHelper::SetTimeOut(response, 300);
    point.ProcessSubscribeResponse(NPT_SUCCESS, request, context, &response, service, nullptr);
  }
  // An event that the device sends; how many reached the listener
  size_t Event(const char* uuid, const char* service, const char* sid, int seq, int value)
  {
    const NPT_String path = NPT_String::Format("http://127.0.0.1:2/%s/%s", uuid, service);
    NPT_HttpRequest request(path, "NOTIFY", NPT_HTTP_PROTOCOL_1_1);
    PLT_UPnPMessageHelper::SetNT(request, "upnp:event");
    PLT_UPnPMessageHelper::SetNTS(request, "upnp:propchange");
    PLT_UPnPMessageHelper::SetSID(request, sid);
    PLT_UPnPMessageHelper::SetSeq(request, seq);
    const NPT_String body = NPT_String::Format(
        "<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\"><e:property><SystemUpdateID>%d</SystemUpdateID>"
        "</e:property></e:propertyset>", value);
    NPT_HttpEntity* entity = new NPT_HttpEntity();
    entity->SetInputStream(body);
    request.SetEntity(entity);
    NPT_HttpResponse response(200, "OK", NPT_HTTP_PROTOCOL_1_1);
    const size_t before = listener.events.size();
    point.ProcessHttpNotify(request, context, response);
    return listener.events.size() - before;
  }
  int Subscribers() { return static_cast<int>(point.m_Subscribers.GetItemCount()); }
  // (what waits for its subscriber is freed by nobody at the end)
  ~ControlPoint()
  {
    PLT_EventNotification* waiting;
    while (NPT_SUCCEEDED(point.m_PendingNotifications.PopHead(waiting)))
      delete waiting;
  }
};
} // unnamed namespace

int main()
{
  {
    ControlPoint c;
    PLT_DeviceDataReference device = Device("uuid-1", "cds");
    c.Add(device);
    PLT_Service* service = device->m_Services[0];
    c.Answer(service, "sid-1");
    Check(c.Subscribers() == 1, "the answer of a device that is there is kept");
    Check(c.Event("uuid-1", "cds", "sid-1", 0, 7) == 1 && c.listener.events.back() == "cds SystemUpdateID=7",
          "and its events reach who listens");
    c.Answer(service, "sid-1");
    Check(c.Subscribers() == 1 && c.Event("uuid-1", "cds", "sid-1", 1, 8) == 1, "a renewal is the same subscription");
    c.point.RemoveDevice(device);
    Check(c.Subscribers() == 0, "gone with its device");
    device = NULL;
    Check(c.Event("uuid-1", "cds", "sid-1", 2, 9) == 0, "and a late event of it reaches nobody");
  }
  {
    // An event that comes before the answer that brings its number waits for it
    ControlPoint c;
    PLT_DeviceDataReference device = Device("uuid-1", "cds");
    c.Add(device);
    Check(c.Event("uuid-1", "cds", "sid-1", 0, 3) == 0, "an event before the answer waits");
    c.Answer(device->m_Services[0], "sid-1");
    Check(c.listener.events.size() == 1, "and is given when the answer comes");
  }
  {
    // The device leaves while the subscription is on its way
    ControlPoint c;
    PLT_DeviceDataReference device = Device("uuid-1", "cds");
    c.Add(device);
    PLT_DeviceDataReference task = device; // what the task holds
    c.point.RemoveDevice(device);
    device = NULL;
    c.Answer(task->m_Services[0], "sid-1");
    Check(c.Subscribers() == 0, "the answer of a device that left is not kept");
    task = NULL; // the task ends: nobody holds the device now
    Check(c.Event("uuid-1", "cds", "sid-1", 0, 1) == 0, "an event of it reaches nobody");
  }
  {
    // It leaves and is back, as another object with the same UUID, before the answer to the first one
    ControlPoint c;
    PLT_DeviceDataReference before = Device("uuid-1", "cds"), now = Device("uuid-1", "cds");
    c.Add(before);
    PLT_DeviceDataReference task = before;
    c.point.RemoveDevice(before);
    before = NULL;
    c.Add(now);
    c.Answer(task->m_Services[0], "sid-1");
    Check(c.Subscribers() == 0, "nor the one of the same device before it was back");
    task = NULL;
    Check(c.Event("uuid-1", "cds", "sid-1", 0, 1) == 0, "nor its events are given");
    c.Answer(now->m_Services[0], "sid-2");
    Check(c.Subscribers() == 1 && c.Event("uuid-1", "cds", "sid-2", 0, 2) == 1, "the one that is there now is kept");
  }
  {
    // Devices inside another one, one of them with the UUID of the one that holds it, which some send
    ControlPoint c;
    PLT_DeviceDataReference root = Device("uuid-1", "cds"), inside = Device("uuid-2", "cms"), same = Device("uuid-1", "avt");
    root->AddEmbeddedDevice(inside);
    root->AddEmbeddedDevice(same);
    c.Add(root);
    c.Answer(inside->m_Services[0], "sid-2");
    c.Answer(same->m_Services[0], "sid-3");
    Check(c.Subscribers() == 2, "a device inside another one is there with it");
    Check(c.Event("uuid-2", "cms", "sid-2", 0, 1) == 1 && c.Event("uuid-1", "avt", "sid-3", 0, 1) == 1, "with its events");
    c.point.RemoveDevice(root);
    Check(c.Subscribers() == 0, "and leaves with it");
    c.Answer(inside->m_Services[0], "sid-4");
    Check(c.Subscribers() == 0, "and what comes for it later is not kept");
  }
  {
    // Two subscriptions to a service: two asked at once, or a renewal answered with another number
    ControlPoint c;
    PLT_DeviceDataReference device = Device("uuid-1", "cds");
    c.Add(device);
    c.Answer(device->m_Services[0], "sid-1");
    c.Answer(device->m_Services[0], "sid-2");
    c.Answer(device->m_Services[0], "sid-3");
    Check(c.Subscribers() == 3 && c.Event("uuid-1", "cds", "sid-2", 0, 1) == 1, "a service subscribed to three times");
    c.point.RemoveDevice(device);
    device = NULL;
    Check(c.Subscribers() == 0, "none is left when the device leaves");
    Check(c.Event("uuid-1", "cds", "sid-3", 0, 1) == 0, "and no event of the others is given");
  }
  std::printf(failed ? "SUBSCRIPTIONS FAILED: %d checks, %d failed\n" : "SUBSCRIPTIONS PASSED: %d checks, %d failed\n",
              checks, failed);
  return failed != 0;
}
