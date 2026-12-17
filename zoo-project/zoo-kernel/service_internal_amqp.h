/**
 * Author : David Saggiorato
 *
 *  Copyright 2015-2022 GeoLabs SARL. All rights reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#ifndef ZOO_AMQP_H
#define ZOO_AMQP_H 1

#ifndef RELY_ON_DB
#error "USE_AMQP requires RELY_ON_DB (the workers table identifies the ZOO-FPM running a job)"
#endif

#include "service.h"
#include <stdint.h>

/**
 * Value returned by send_msg_to when a mandatory message was returned by the
 * broker because no queue is bound with its routing key
 */
#define ZOO_AMQP_RETURNED 1

#ifndef AMQP_HEARTBEAT_SECONDS
#define AMQP_HEARTBEAT_SECONDS 30
#endif

int init_amqp(maps*);
int bind_amqp();
int bind_queue();
int init_confirmation();
int init_consumer();
uint64_t consumer_amqp(char ** m);
int send_msg(const char * msg, const char * content_type);
int send_msg_to(const char * msg, const char * content_type, const char * pccExchange, const char * pccRoutingKey, int iMandatory);
char* getControlQueueName(const char* pccTarget);
int bind_control_queue(const char* pccTarget);
void release_amqp_after_fork();
int close_amqp();
int consumer_ack_amqp(uint64_t delivery_tag);
void publish_amqp_msg(maps*,int*,map*,maps*,maps*);
void publish_amqp_msg_to(maps*,int*,map*,maps*,maps*,const char*);

#endif
